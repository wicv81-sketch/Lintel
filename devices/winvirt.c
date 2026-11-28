#include "winvirt.h"
#include "winvirt_nvme.h"
#include "sysreg.h"
#include "timer.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

static pthread_mutex_t input_mu=PTHREAD_MUTEX_INITIALIZER;
static HvWinvirt *input_board;
void hv_winvirt_send_key(uint8_t usage,int down) {
    pthread_mutex_lock(&input_mu);
    if(input_board) hv_xhci_key(input_board->usb,usage,down);
    pthread_mutex_unlock(&input_mu);
}
static uint64_t tick(HvMachine *m,HvCpu *cpu) {
    HvWinvirt *b=m->tick_opaque;
    if(cpu->index) return hv_timer_update(b->gic,cpu);
    hv_dev_lock(m);
    uint64_t deadline=hv_timer_update(b->gic,cpu);
    hv_pl031_tick(b->rtc);hv_xhci_poll(b->usb);
    hv_dev_unlock(m);return deadline;
}
/* Never truncate or resize an existing disk. Only a newly created image is
 * sized, and failed initial creation removes just that new file. */
static int system_open(HvDisk *d,const char *path,int create) {
    int fresh=0,fd=-1;
    if(create) {
        fd=open(path,O_RDWR|O_CREAT|O_EXCL|O_NOFOLLOW,0600);
        if(fd>=0) fresh=1;
        else if(errno!=EEXIST) return -1;
    }
    if(fd<0) fd=open(path,O_RDWR|O_NOFOLLOW);
    if(fd<0) return -1;
    struct stat st;
    if((fresh && ftruncate(fd,(off_t)64<<30)) || fstat(fd,&st) || !S_ISREG(st.st_mode) ||
       st.st_size<=0 || ((uint64_t)st.st_size&511) || (create && (uint64_t)st.st_size<(64ull<<30))) {
        int saved=errno?errno:EINVAL;close(fd);if(fresh)unlink(path);errno=saved;return -1;
    }
    *d=(HvDisk){.fd=fd,.wfd=-1,.size=(uint64_t)st.st_size};return 0;
}
static char *system_path(const char *iso) {
    const char *slash=strrchr(iso,'/');size_t prefix=slash?(size_t)(slash-iso)+1:0;
    const char name[]="windows-system.raw";
    if(prefix>SIZE_MAX-sizeof name) return NULL;
    char *path=malloc(prefix+sizeof name);if(!path)return NULL;
    memcpy(path,iso,prefix);memcpy(path+prefix,name,sizeof name);return path;
}
int hv_winvirt_create(HvWinvirt *b,HvMachine *m,HvCpu *cpu,int ncpus,uint64_t ram_size,const char *disk_path) {
    memset(b,0,sizeof *b);
    b->disk.fd=b->disk.wfd=b->system_disk.fd=b->system_disk.wfd=-1;
    b->m=m;b->cpu=cpu;b->ncpus=ncpus<1?1:ncpus>HV_MAX_CPUS?HV_MAX_CPUS:ncpus;b->ram_size=ram_size;
    b->ram=mmap(NULL,ram_size,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANON,-1,0);
    b->flash=mmap(NULL,WINVIRT_FLASH_SIZE,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANON,-1,0);
    if(b->ram==MAP_FAILED || b->flash==MAP_FAILED) goto failed;
    hv_machine_add_ram(m,WINVIRT_FLASH,WINVIRT_FLASH_SIZE,b->flash,0);
    hv_machine_add_ram(m,WINVIRT_MEM,ram_size,b->ram,0);
    b->gic=hv_gicv3_create(m,WINVIRT_GIC_DIST,WINVIRT_GIC_REDIST);if(!b->gic)goto failed;
    b->uart=hv_pl011_create(m,b->gic,WINVIRT_UART,32+WINVIRT_IRQ_UART);
    b->rtc=hv_pl031_create(m,b->gic,WINVIRT_RTC,32+WINVIRT_IRQ_RTC);
    b->nvflash=hv_cfi_flash_create(m,WINVIRT_NVFLASH,WINVIRT_NVFLASH_SIZE);
    b->pcie=hv_pcie_create(m,b->gic,WINVIRT_PCIE_ECAM,WINVIRT_PCIE_ECAM_SIZE,WINVIRT_PCIE_MMIO,WINVIRT_PCIE_MMIO_SIZE,32+WINVIRT_IRQ_PCIE);
    if(!b->uart || !b->rtc || !b->nvflash || !b->pcie) goto failed;
    b->pcie->swizzle=1;b->usb=hv_xhci_create(m,b->pcie);if(!b->usb)goto failed;
    if(disk_path) {
        const char *ext=strrchr(disk_path,'.');int iso=ext && !strcasecmp(ext,".iso");
        if(iso) {
            /* An optical-sector namespace lets EDK2's El Torito driver inspect
             * the ISO. Windows' acceptance of this namespace still needs a
             * real WinPE test; do not claim USB/CD compatibility from this. */
            if(hv_disk_open(&b->disk,disk_path,0,1))goto failed;
            b->boot_nvme=wn_create(m,b->pcie,&b->disk,11);if(!b->boot_nvme)goto failed;
            char *target=system_path(disk_path);if(!target)goto failed;
            int rc=system_open(&b->system_disk,target,1);
            fprintf(stderr,"winvirt: system disk %s: %s\n",target,rc?strerror(errno):"64 GiB or larger, writable NVMe");
            free(target);if(rc)goto failed;
            b->system_nvme=wn_create(m,b->pcie,&b->system_disk,9);if(!b->system_nvme)goto failed;
        } else {
            if(system_open(&b->system_disk,disk_path,0))goto failed;
            b->system_nvme=wn_create(m,b->pcie,&b->system_disk,9);if(!b->system_nvme)goto failed;
        }
    }
    b->fwcfg=hv_fwcfg_create(m,WINVIRT_FWCFG,ram_size,b->ncpus);
    if(!b->fwcfg || hv_winvirt_install_acpi(b))goto failed;
    b->ramfb=hv_ramfb_create(m,b->fwcfg);if(!b->ramfb)goto failed;
    m->tick=tick;m->tick_opaque=b;cpu->m=m;
    pthread_mutex_lock(&input_mu);input_board=b;pthread_mutex_unlock(&input_mu);
    return 0;
failed:
    fprintf(stderr,"winvirt: Windows board creation failed: %s\n",strerror(errno));
    hv_winvirt_destroy(b);return -1;
}
int hv_winvirt_load_firmware(HvWinvirt *b,const char *path) {
    FILE *f=fopen(path,"rb");if(!f)return -1;
    size_t n=fread(b->flash,1,WINVIRT_FLASH_SIZE,f);
    int bad=ferror(f),more=fgetc(f)!=EOF;fclose(f);return !n||more||bad?-1:0;
}
void hv_winvirt_reset_cpu(HvWinvirt *b) {
    b->m->cntvoff=hv_counter();
    for(int i=0;i<b->ncpus;i++) {
        HvCpu *c=&b->cpu[i];hv_cpu_reset_index(c,b->m,(uint32_t)i);
        c->mpidr=0x80000000u|(uint32_t)i;c->pc=WINVIRT_FLASH;c->x[0]=WINVIRT_MEM;c->off=i!=0;
    }
}
void hv_winvirt_destroy(HvWinvirt *b) {
    pthread_mutex_lock(&input_mu);if(input_board==b)input_board=NULL;
    if(b->usb){pthread_mutex_destroy(&b->usb->mu);free(b->usb);}
    pthread_mutex_unlock(&input_mu);
    wn_destroy(b->boot_nvme);wn_destroy(b->system_nvme);
    if(b->disk.fd>=0)hv_disk_close(&b->disk);
    if(b->system_disk.fd>=0)hv_disk_close(&b->system_disk);
    hv_fwcfg_destroy(b->fwcfg);free(b->ramfb);
    free(b->pcie);free(b->uart);free(b->rtc);hv_cfi_flash_destroy(b->nvflash);
    if(b->gic){pthread_mutex_destroy(&b->gic->mu);free(b->gic);}
    if(b->flash && b->flash!=MAP_FAILED)munmap(b->flash,WINVIRT_FLASH_SIZE);
    if(b->ram && b->ram!=MAP_FAILED)munmap(b->ram,b->ram_size);
    memset(b,0,sizeof *b);b->disk.fd=b->disk.wfd=b->system_disk.fd=b->system_disk.wfd=-1;
}
