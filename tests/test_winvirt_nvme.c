#define HV_NVME_TEST
#include "../devices/winvirt_nvme.h"
#include <assert.h>
#include <stdio.h>

static uint8_t storage[1u<<20];
static unsigned flushes;
int hv_disk_read(HvDisk *d,uint64_t off,void *buf,uint64_t len) {
    if(off>d->size || len>d->size-off)return -1;
    memcpy(buf,storage+off,(size_t)len);return 0;
}
int hv_disk_write(HvDisk *d,uint64_t off,const void *buf,uint64_t len) {
    if(d->readonly || off>d->size || len>d->size-off)return -1;
    memcpy(storage+off,buf,(size_t)len);return 0;
}
int hv_disk_flush(HvDisk *d) {(void)d;flushes++;return 0;}
static HvMachine machine;
static uint16_t cid=1;
static void reg(HvWinNvme *n,uint64_t off,uint64_t val,unsigned size) {wn_write(&n->pci,0,off,val,size);}
static unsigned submit(HvWinNvme *n,unsigned q,uint8_t cmd[64],uint32_t *result) {
    WnQueue *s=&n->sq[q],*c=&n->cq[s->cq];
    unsigned at=c->tail;
    cmd[2]=(uint8_t)cid;cmd[3]=(uint8_t)(cid>>8);cid++;
    memcpy(machine.ram+s->base+64u*s->tail,cmd,64);
    reg(n,0x1000+8*q,(s->tail+1)%s->size,4);
    assert(c->pending);
    uint8_t *e=machine.ram+c->base+16*at;
    assert((wn_get32(e+12)&65535)==(unsigned)(cid-1));
    assert((wn_get32(e+8)>>16)==q);
    unsigned status=wn_get32(e+12)>>17;
    if(result)*result=wn_get32(e);
    reg(n,0x1004+8*s->cq,(c->head+1)%c->size,4);
    return status;
}
int main(void) {
    HvDisk disk={.fd=7,.wfd=-1,.size=sizeof storage}; HvPcie pci={0};
    HvWinNvme *n=wn_create(&machine,&pci,&disk,9);assert(n);
    assert(wn_read(&n->pci,0,8,4)==0x00010300);
    assert((wn_read(&n->pci,0,0,8)&(1ull<<37))!=0);
    reg(n,0x24,7|(7u<<16),4);reg(n,0x28,0x1000,8);reg(n,0x30,0x2000,8);
    reg(n,0x14,1|(6u<<16)|(4u<<20),4);assert(n->csts==1);
    uint8_t c[64]={0};c[0]=6;wn_put64(c+24,0x8000);wn_put32(c+40,1);
    assert(submit(n,0,c,NULL)==0);assert(wn_get32(machine.ram+0x8000+516)==1);
    memset(c,0,64);c[0]=6;wn_put32(c+4,1);wn_put64(c+24,0x8000);
    assert(submit(n,0,c,NULL)==0);assert(wn_get64(machine.ram+0x8000)==sizeof storage/512);
    assert(machine.ram[0x8000+130]==9);
    memset(c,0,64);c[0]=5;wn_put64(c+24,0x3000);wn_put32(c+40,1|(7u<<16));wn_put32(c+44,3);
    assert(submit(n,0,c,NULL)==0);
    memset(c,0,64);c[0]=1;wn_put64(c+24,0x4000);wn_put32(c+40,1|(7u<<16));wn_put32(c+44,1|(1u<<16));
    assert(submit(n,0,c,NULL)==0);
    memset(machine.ram+0x8000,0x5a,4096);
    memset(c,0,64);c[0]=1;wn_put32(c+4,1);wn_put64(c+24,0x8000);wn_put32(c+48,7|(1u<<30));
    assert(submit(n,1,c,NULL)==0);assert(storage[0]==0x5a && storage[4095]==0x5a && flushes);
    memset(machine.ram+0x8000,0,4096);c[0]=2;
    assert(submit(n,1,c,NULL)==0);assert(machine.ram[0x8000]==0x5a);
    // Unaligned first PRP, a second page, then a real PRP list.
    c[0]=1;wn_put64(c+24,0x8f00);wn_put64(c+32,0xa000);wn_put32(c+48,1);
    memset(machine.ram+0x8f00,0x11,256);memset(machine.ram+0xa000,0x22,768);
    assert(submit(n,1,c,NULL)==0);assert(storage[255]==0x11 && storage[256]==0x22);
    wn_put64(c+24,0x8000);wn_put64(c+32,0xb000);wn_put32(c+48,23);
    wn_put64(machine.ram+0xb000,0xc000);wn_put64(machine.ram+0xb008,0xd000);
    memset(machine.ram+0x8000,0x33,4096);memset(machine.ram+0xc000,0x44,4096);memset(machine.ram+0xd000,0x55,4096);
    assert(submit(n,1,c,NULL)==0);assert(storage[4096]==0x44 && storage[8192]==0x55);
    // Invalid PRPs must fail without changing the disk.
    wn_put64(c+32,UINT64_MAX-4095);assert(submit(n,1,c,NULL)==4);assert(storage[8192]==0x55);
    wn_put64(c+24,0x8000);wn_put64(c+32,0);wn_put32(c+48,0);wn_put64(c+40,UINT64_MAX);
    assert(submit(n,1,c,NULL)==0x80);
    wn_put64(c+40,0);wn_put32(c+4,2);assert(submit(n,1,c,NULL)==0x0b);
    wn_put32(c+4,1);disk.readonly=1;assert(submit(n,1,c,NULL)==0x20);disk.readonly=0;
    c[0]=0;assert(submit(n,1,c,NULL)==0);
    // Multiple wraps exercise completion phase and queue-head accounting.
    for(unsigned i=0;i<40;i++)assert(submit(n,1,c,NULL)==0);
    // Backpressure: fill the CQ, stop consuming, then release one entry.
    for(unsigned i=0;i<8;i++) {
        WnQueue *s=&n->sq[1];memcpy(machine.ram+s->base+64*s->tail,c,64);
        reg(n,0x1008,(s->tail+1)%s->size,4);
    }
    assert(n->cq[1].pending==8 && n->pci.intx);
    reg(n,0x0c,1,4);assert(!n->pci.intx);reg(n,0x10,1,4);assert(n->pci.intx);
    reg(n,0x100c,n->cq[1].head,4);assert(!n->cq[1].pending && !n->pci.intx);
    reg(n,0x14,0,4);assert(n->csts==0 && !n->sq[1].size);
    reg(n,0x28,0x1001,8);reg(n,0x14,1|(6u<<16)|(4u<<20),4);assert(n->csts==2);
    wn_destroy(n);
    disk.readonly=1;n=wn_create(&machine,&pci,&disk,11);assert(n && n->shift==11);wn_destroy(n);
    puts("NVMe device tests passed (mock RAM/PCI/disk backends; not a Windows boot test)");
    return 0;
}
