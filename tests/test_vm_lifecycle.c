/* Mock backends around ACTUAL functions extracted from host/vm.c.
 * No Windows, JIT, Apple frameworks or emulated devices run in this test. */
#define _GNU_SOURCE
#include <assert.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../host/disk.h"
#include "vm_test_types.inc"
#define HV_MAX_CPUS 8
#define HV_HALT_NONE 0
#define HV_HALT_SAVE 1
#define HV_HALT_HOST 2
#define HID_RIGHT_CONTROL 0xe4
#define LINUX_KEY_RIGHTCTRL 97
#define os_unfair_lock_lock pthread_mutex_lock
#define os_unfair_lock_unlock pthread_mutex_unlock

typedef struct { int log, gen_checks, slow_mem, big_lock_on; uint64_t cntvoff; } HvMachine;
typedef struct { _Atomic int halted; uint64_t cntvoff; } HvCpu;
typedef struct { void *net, *snd, *vusb, *pvg, *usb, *root_blk, *aux_blk; void (*poll)(void); } HvVmapple;
typedef struct { HvDisk disk, system_disk; void *usb; } HvWinvirt;
typedef struct { uint32_t nr_cpus; uint64_t ecid, seed; uint8_t mac_en0[6]; unsigned run_installer1, run_installer2; } HvCfgParams;
static HvMachine m;
static HvCpu cpus[HV_MAX_CPUS];
static HvVmapple board;
static HvWinvirt winboard;
static _Atomic enum HvVmBoardKind board_kind;
static HvDisk disk={.fd=-1,.wfd=-1}, aux={.fd=-1,.wfd=-1};
static int ncpus, machine_created, signals_installed=1, primary_started, sound_on, net_on;
static pthread_t primary_thread, secondary_threads[HV_MAX_CPUS], kicker;
static int secondary_started[HV_MAX_CPUS], kicker_started, cpu0_ours;
static _Atomic int kicker_stopped, input_stopping=1;
static pthread_mutex_t display_lock=PTHREAD_MUTEX_INITIALIZER, pause_mu=PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t input_mu=PTHREAD_MUTEX_INITIALIZER, rctrl_lock=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t pause_cv=PTHREAD_COND_INITIALIZER;
static int display_layer_set, pause_state, pause_clean, run_ended, rctrl_user, rctrl_click;
static void *display_layer;
static _Atomic(void *) display_pvg;
static HvWinvirt *input_board;
static uint64_t boot_args_offset, paused_counter;
static double boot_last_scan;
static int64_t paused_wall_ns;
static void (*extra_poll)(void), (*exit_cb)(int);
static struct sigaction prior_ill, prior_bus, prior_segv;

enum Fault { OK, DISK_OPEN, AUX_OPEN, JIT_INIT, WIN_CREATE, FIRMWARE, DTB, MAC_CREATE, ROM };
static enum Fault fault;
static void *jit_memory, *win_memory, *mac_memory;
static int open_files, win_destroyed, mac_destroyed, flush_system, flush_optical, flush_mac;
static int block_stops, block_starts, halt_calls, start_calls, exit_calls;
static int win_hid, win_linux, mac_hid, mac_linux;
static unsigned last_usage;
static int win_usb_token, mac_usb_token, root_token, aux_token;

static void on_ill(int a,siginfo_t *b,void *c) { (void)a;(void)b;(void)c; }
static void stop_pointer(void) { atomic_store(&input_stopping,1); }
static void board_poll(void) { }
static int hv_machine_init(HvMachine *p,size_t bytes) {
    (void)p;(void)bytes; assert(!jit_memory); jit_memory=malloc(1); assert(jit_memory);
    return fault==JIT_INIT?-1:0; /* even a partial init must be unwound */
}
static int hv_machine_init_jit(HvMachine *p,void *rx,void *rw,size_t n) { (void)rx;(void)rw; return hv_machine_init(p,n); }
static void hv_machine_free(HvMachine *p) { (void)p;free(jit_memory);jit_memory=NULL; }
int hv_disk_open(HvDisk *d,const char *path,uint64_t offset,int ro) {
    (void)path;(void)offset;
    if((d==&disk && fault==DISK_OPEN)||(d==&aux && fault==AUX_OPEN)) return -1;
    assert(d->fd<0); d->fd=d==&disk?101:102; d->readonly=ro; open_files++; return 0;
}
void hv_disk_close(HvDisk *d) { if(d->fd>=0) { open_files--; assert(open_files>=0); } d->fd=d->wfd=-1; }
int hv_disk_flush(HvDisk *d) {
    if(d==&winboard.system_disk) flush_system++;
    else if(d==&winboard.disk) flush_optical++;
    else { assert(d==&disk||d==&aux);flush_mac++; }
    assert(d->fd>=0);return 0;
}
static void hv_winvirt_destroy(HvWinvirt *b) {
    assert(board_kind==HV_VM_BOARD_WINDOWS);win_destroyed++;
    pthread_mutex_lock(&input_mu);input_board=NULL;pthread_mutex_unlock(&input_mu);
    hv_disk_close(&b->disk);hv_disk_close(&b->system_disk);
    free(win_memory);win_memory=NULL;b->usb=NULL;
}
static int hv_winvirt_create(HvWinvirt *b,HvMachine *p,HvCpu *c,int n,uint64_t bytes,const char *path) {
    (void)p;(void)c;(void)n;(void)bytes; assert(board_kind==HV_VM_BOARD_WINDOWS && !win_memory);
    *b=(HvWinvirt){.disk={.fd=-1,.wfd=-1},.system_disk={.fd=-1,.wfd=-1}};
    win_memory=malloc(1);assert(win_memory);
    if(path) {
        b->system_disk.fd=202;open_files++;
        if(strstr(path,".iso")) { b->disk.fd=201;b->disk.readonly=1;open_files++; }
    }
    if(fault==WIN_CREATE) { hv_winvirt_destroy(b);return -1; }
    b->usb=&win_usb_token;
    pthread_mutex_lock(&input_mu);input_board=b;pthread_mutex_unlock(&input_mu);return 0;
}
static int hv_winvirt_load_firmware(HvWinvirt *b,const char *path) { (void)b;(void)path;return fault==FIRMWARE?-1:0; }
static int hv_winvirt_install_dtb(HvWinvirt *b) { (void)b;return fault==DTB?-1:0; }
static void hv_winvirt_reset_cpu(HvWinvirt *b) { (void)b; }
static int hv_vmapple_create(HvVmapple *b,HvMachine *p,HvCpu *c,uint64_t bytes,HvDisk *d,HvDisk *a,HvCfgParams *cfg,const uint8_t *mac) {
    (void)p;(void)c;(void)bytes;(void)d;(void)a;(void)cfg;(void)mac;
    assert(board_kind==HV_VM_BOARD_MAC && !mac_memory);mac_memory=malloc(1);assert(mac_memory);
    b->usb=&mac_usb_token;b->root_blk=&root_token;b->aux_blk=&aux_token;
    return fault==MAC_CREATE?-1:0;
}
static int hv_vmapple_load_rom(HvVmapple *b,const char *path) { (void)b;(void)path;return fault==ROM?-1:0; }
static void hv_vmapple_reset_cpu(HvVmapple *b) { (void)b; }
static void hv_vmapple_destroy(HvVmapple *b) {
    assert(board_kind==HV_VM_BOARD_MAC);mac_destroyed++;free(mac_memory);mac_memory=NULL;memset(b,0,sizeof *b);
}
static int hv_net_attach(HvMachine *p,void *net) { (void)p;(void)net;return 0; }
static void hv_net_detach(void) { }
static void hv_audio_attach(void *snd) { (void)snd; }
static void hv_audio_detach(void) { }
static void hv_usb_probe_start(void *usb) { (void)usb; }
static void hv_pvg_lite_set_layer(void *pvg,void *layer) { (void)pvg;(void)layer; }
static void hv_pvg_lite_quiesce(void *pvg) { (void)pvg; }
static void hv_dev_lock(HvMachine *p) { (void)p; }
static void hv_dev_unlock(HvMachine *p) { (void)p; }
static uint64_t hv_counter(void) { return 100; }
static void hv_virtio_blk_stop(void *p) { (void)p;assert(board_kind==HV_VM_BOARD_MAC);block_stops++; }
static void hv_virtio_blk_start(void *p) { (void)p;assert(board_kind==HV_VM_BOARD_MAC);block_starts++; }
static int hv_virtio_blk_idle(void *p) { (void)p;return 1; }
static void hv_virtio_snd_resume(void *p) { (void)p; }
static void hv_machine_halt(HvMachine *p,int reason) { (void)p;if(reason==HV_HALT_SAVE) assert(board_kind==HV_VM_BOARD_MAC);halt_calls++; }
static void hv_vm_cpu_qos(void) { }
static int hv_vm_run_cpu0(void) { return 0; }
static uint64_t hv_vm_resume_counter(uint64_t counter,int64_t wall) { (void)wall;return counter; }
static int hv_vm_start(int ours,void (*cb)(int)) { (void)ours;(void)cb;start_calls++;run_ended=0;return 0; }
static void hv_xhci_key(void *usb,uint8_t usage,int down) {
    (void)down;last_usage=usage;
    if(usb==&win_usb_token) win_hid++;
    else { assert(usb==&mac_usb_token);mac_hid++; }
}
static void hv_xhci_key_linux(void *usb,uint16_t code,int down) {
    (void)down;last_usage=code;
    if(usb==&win_usb_token) win_linux++;
    else { assert(usb==&mac_usb_token);mac_linux++; }
}
/* All functions below are generated verbatim from production sources. */
#include "vm_test_source.inc"

static void clean(void) {
    assert(!machine_created && board_kind==HV_VM_BOARD_NONE && ncpus==0);
    assert(!jit_memory && !win_memory && !mac_memory && !input_board && !open_files);
    assert(disk.fd<0 && aux.fd<0 && !atomic_load(&display_pvg));
}
static void reset_counts(void) {
    win_destroyed=mac_destroyed=flush_system=flush_optical=flush_mac=0;
    block_stops=block_starts=halt_calls=start_calls=exit_calls=0;
    win_hid=win_linux=mac_hid=mac_linux=0;
}
static void after_windows_exit(int reason) {
    assert(reason==0 && !block_stops && !flush_mac && !flush_optical);
    assert(flush_system==1);exit_calls++;hv_vm_destroy();
}
int main(void) {
    HvVmConfig w={.firmware="UEFI.fd",.disk="installer.iso",.ncpus=99,.no_sound=1,.no_net=1};
    HvVmConfig mac={.rom="ROM.bin",.disk="disk.raw",.aux="aux.raw",.ncpus=2,.no_sound=1,.no_net=1};
    char error[256];unsigned scenarios=0;
    for(unsigned round=0;round<30;round++) {
        for(int f=OK;f<=DTB;f++) {
            if(f==DISK_OPEN||f==AUX_OPEN) continue;
            reset_counts();fault=(enum Fault)f;sound_on=1;
            assert((hv_vm_create(&w,error,sizeof error)==0)==(f==OK));
            if(f!=OK) assert(error[0]);
            if(f==OK) {
                assert(ncpus==HV_MAX_CPUS && !sound_on);
                int halted=halt_calls;
                assert(hv_vm_pause()==-1 && hv_vm_finish_pause()==-1 && hv_vm_continue()==-1 && !hv_vm_paused());
                assert(halt_calls==halted && !atomic_load(&input_stopping));
                hv_vm_key_hid(HID_RIGHT_CONTROL,1);hv_vm_key(LINUX_KEY_RIGHTCTRL,1);
                assert(win_hid==1 && win_linux==1 && !mac_hid && !mac_linux);
                hv_vm_flush_disks();assert(flush_system==1 && !flush_optical && !flush_mac);
                hv_vm_destroy();
            } else hv_vm_destroy(); /* same rollback required of native bridge */
            assert(!mac_destroyed);clean();
            int count=win_destroyed;hv_vm_destroy();assert(win_destroyed==count);clean();scenarios++;
        }
        enum Fault mac_faults[]={DISK_OPEN,AUX_OPEN,JIT_INIT,MAC_CREATE,ROM,OK};
        for(unsigned i=0;i<sizeof mac_faults/sizeof *mac_faults;i++) {
            reset_counts();fault=mac_faults[i];
            assert((hv_vm_create(&mac,error,sizeof error)==0)==(fault==OK));
            if(fault==OK) {
                hv_vm_key_hid(HID_RIGHT_CONTROL,1);hv_vm_key(LINUX_KEY_RIGHTCTRL,1);
                assert(mac_hid==2 && !win_hid && !win_linux);
                for(int c=0;c<ncpus;c++) atomic_store(&cpus[c].halted,HV_HALT_SAVE);
                assert(!hv_vm_finish_pause() && hv_vm_paused() && block_stops==2 && flush_mac==2);
                int old_keys=mac_hid;hv_vm_key_hid(4,0);assert(mac_hid==old_keys+1); /* preserve paused Mac key-up handling */
                assert(!hv_vm_continue() && start_calls==1 && block_starts==2);
            }
            hv_vm_destroy();assert(!win_destroyed);clean();hv_vm_destroy();clean();scenarios++;
        }
        /* Simulate the CPU-0 -> flush -> native exit callback -> destroy path. */
        reset_counts();fault=OK;assert(!hv_vm_create(&w,error,sizeof error));
        exit_cb=after_windows_exit;cpu0_thread(NULL);exit_cb=NULL;
        assert(exit_calls==1);clean();scenarios++;
    }
    reset_counts();fault=OK;w.disk="installed.raw";assert(!hv_vm_create(&w,error,sizeof error));
    hv_vm_flush_disks();assert(flush_system==1 && !flush_optical);hv_vm_destroy();clean();scenarios++;
    w.disk=NULL;assert(!hv_vm_create(&w,error,sizeof error));reset_counts();
    hv_vm_flush_disks();assert(!flush_system && !flush_optical && !flush_mac);hv_vm_destroy();clean();scenarios++;
    hv_vm_key_hid(4,1);hv_vm_key(30,1);assert(!win_hid && !win_linux && !mac_hid && !mac_linux);
    assert(hv_vm_pause()==-1 && hv_vm_finish_pause()==-1 && hv_vm_continue()==-1 && !hv_vm_paused());
    printf("Host-flow tests passed: %u mixed Windows/Mac startup, injected-failure, teardown and exit scenarios; keyboard routing, flush ordering and unsupported Windows pause guards\n",scenarios);
    return 0;
}
