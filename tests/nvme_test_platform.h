#ifndef NVME_TEST_PLATFORM_H
#define NVME_TEST_PLATFORM_H
#include <stdint.h>
#include <stddef.h>
typedef struct { uint8_t ram[2u<<20]; } HvMachine;
typedef struct { int fd,wfd;uint64_t offset,size;int readonly; } HvDisk;
typedef struct HvPciDev {
    uint8_t config[4096]; void *opaque; int intx;
    uint64_t (*bar_read)(struct HvPciDev *,int,uint64_t,unsigned);
    void (*bar_write)(struct HvPciDev *,int,uint64_t,uint64_t,unsigned);
} HvPciDev;
typedef struct { int count; } HvPcie;
static void *hv_phys_ptr(HvMachine *m,uint64_t pa,size_t bytes) {
    return pa<=sizeof m->ram && bytes<=sizeof m->ram-pa?m->ram+pa:NULL;
}
static unsigned invalidations;
static void hv_invalidate_code(HvMachine *m,uint64_t pa) {(void)m;(void)pa;invalidations++;}
static void hv_pci_init(HvPciDev *d,uint16_t v,uint16_t id,uint32_t c,uint16_t sv,uint16_t si) {
    (void)sv;(void)si; d->config[0]=(uint8_t)v;d->config[1]=(uint8_t)(v>>8);
    d->config[2]=(uint8_t)id;d->config[3]=(uint8_t)(id>>8);
    for(int i=0;i<4;i++)d->config[8+i]=(uint8_t)(c>>(8*i));
}
static void hv_pci_add_bar(HvPciDev *d,int bar,uint64_t size,int is64) { (void)d;(void)bar;(void)size;(void)is64; }
static int hv_pcie_attach(HvPcie *p,HvPciDev *d) { (void)d;return p->count++; }
static void hv_pci_set_intx(HvPciDev *d,int level) {d->intx=level;}
int hv_disk_read(HvDisk *,uint64_t,void *,uint64_t);
int hv_disk_write(HvDisk *,uint64_t,const void *,uint64_t);
int hv_disk_flush(HvDisk *);
#endif
