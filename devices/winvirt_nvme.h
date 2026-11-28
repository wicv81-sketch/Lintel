/* Board-private, header-only NVMe 1.3 device. Kept here so both existing
 * macOS and iOS build paths compile the same implementation with winvirt.c.
 * Synchronous I/O; one namespace/controller; 4K PRPs; legacy INTx only.
 * The guest must hold the board device lock when accessing registers.
 */
#ifndef WINVIRT_NVME_H
#define WINVIRT_NVME_H
#ifdef HV_NVME_TEST
#include "../tests/nvme_test_platform.h"
#else
#include "pcie.h"
#include "disk.h"
#endif
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>

#define WN_QUEUES 5
#define WN_DEPTH 64
#define WN_MAX_IO (128u * 1024u)
typedef struct { uint64_t base; uint16_t size, head, tail, cq, pending; uint8_t phase, irq; } WnQueue;
typedef struct HvWinNvme {
    HvPciDev pci;
    HvMachine *m;
    HvDisk *disk;
    WnQueue sq[WN_QUEUES], cq[WN_QUEUES];
    uint64_t asq, acq;
    uint32_t cc, csts, aqa, mask;
    unsigned shift;
} HvWinNvme;

static uint32_t wn_get32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24; }
static uint64_t wn_get64(const uint8_t *p) { return wn_get32(p) | (uint64_t)wn_get32(p+4)<<32; }
static void wn_put32(uint8_t *p, uint32_t v) { for (int i=0;i<4;i++) p[i]=(uint8_t)(v>>(8*i)); }
static void wn_put64(uint8_t *p, uint64_t v) { wn_put32(p,(uint32_t)v); wn_put32(p+4,(uint32_t)(v>>32)); }
static void *wn_ptr(HvWinNvme *n, uint64_t pa, size_t bytes) {
    if (!pa || bytes > UINT64_MAX-pa) return NULL;
    return hv_phys_ptr(n->m, pa, bytes);
}
static void wn_irq(HvWinNvme *n) {
    int level=0;
    for (int i=0;i<WN_QUEUES;i++) level |= n->cq[i].irq && n->cq[i].pending;
    hv_pci_set_intx(&n->pci, level && !(n->mask&1));
}
/* Validate every PRP before copying anything, including the optional PRP list.
 * This device advertises MDTS=5, so no PRP-list chaining is needed. */
static int wn_prps(HvWinNvme *n, const uint8_t *cmd, void *buffer, size_t bytes, int to_guest) {
    void *pages[34]; size_t lengths[34], count=0, left=bytes;
    uint64_t p=wn_get64(cmd+24), second=wn_get64(cmd+32);
    if (!p || !bytes || bytes>WN_MAX_IO) return -1;
    size_t first=4096-(size_t)(p&4095);
    if (first>left) first=left;
    pages[count]=wn_ptr(n,p,first); lengths[count++]=first; left-=first;
    size_t index=0;
    while (left) {
        if (second&4095) return -1;
        if (bytes-first<=4096) p=second;
        else {
            const uint8_t *entry=wn_ptr(n,second+8*index++,8);
            if (!entry) return -1;
            p=wn_get64(entry);
        }
        if (p&4095) return -1;
        size_t len=left<4096?left:4096;
        if (count>=34) return -1;
        pages[count]=wn_ptr(n,p,len); lengths[count++]=len; left-=len;
    }
    for (size_t i=0;i<count;i++) if (!pages[i]) return -1;
    uint8_t *b=buffer;
    for (size_t i=0;i<count;i++) {
        if (to_guest) memcpy(pages[i],b,lengths[i]); else memcpy(b,pages[i],lengths[i]);
        b+=lengths[i];
    }
    return 0;
}
static int wn_identify(HvWinNvme *n, const uint8_t *c) {
    uint8_t data[4096]={0}; unsigned cns=wn_get32(c+40)&255;
    if (cns==1) {
        data[0]=0x36; data[1]=0x1b; data[2]=0x36; data[3]=0x1b;
        memset(data+4,' ',20+40+8);
        memcpy(data+4,n->disk->readonly?"LINTEL-BOOT-MEDIA":"LINTEL-SYSTEM-DISK",n->disk->readonly?17:18);
        memcpy(data+24,"Lintel virtual NVMe",19); memcpy(data+64,"0.1",3);
        data[77]=5; data[78]=1; wn_put32(data+80,0x00010300);
        data[259]=3; /* AERL: four outstanding asynchronous requests */
        data[512]=0x66; data[513]=0x44;
        wn_put32(data+516,1); data[525]=1; /* one namespace, volatile write cache */
    } else if (cns==0 && wn_get32(c+4)==1) {
        uint64_t blocks=n->disk->size>>n->shift;
        wn_put64(data,blocks); wn_put64(data+8,blocks); wn_put64(data+16,blocks);
        data[130]=(uint8_t)n->shift; /* LBA format 0, no metadata */
        data[120]=0x02; data[127]=n->disk->readonly?2:1;
    } else if (cns==2) {
        if (wn_get32(c+4)==0) wn_put32(data,1);
    } else if (cns==3 && wn_get32(c+4)==1) {
        data[0]=1; data[1]=8; data[4]=0x02; data[11]=n->disk->readonly?2:1;
    } else return 2;
    return wn_prps(n,c,data,sizeof data,1)?4:0;
}
static int wn_admin(HvWinNvme *n, const uint8_t *c, uint32_t *result) {
    uint32_t a=wn_get32(c+40), b=wn_get32(c+44);
    unsigned qid=a&65535, depth=(a>>16)+1;
    switch(c[0]) {
    case 6: return wn_identify(n,c);
    case 5: /* Create I/O completion queue: physically contiguous, vector 0 */
        if (!qid || qid>=WN_QUEUES || depth>WN_DEPTH || depth<2 || n->cq[qid].size || !(b&1) || (b>>16) ||
            (wn_get64(c+24)&4095) || !wn_ptr(n,wn_get64(c+24),16u*depth)) return 2;
        n->cq[qid]=(WnQueue){.base=wn_get64(c+24),.size=(uint16_t)depth,.phase=1,.irq=!!(b&2)};
        return 0;
    case 1: /* Create I/O submission queue */
        if (!qid || qid>=WN_QUEUES || depth>WN_DEPTH || depth<2 || n->sq[qid].size || !(b&1) ||
            !(b>>16) || (b>>16)>=WN_QUEUES || !n->cq[b>>16].size ||
            (wn_get64(c+24)&4095) || !wn_ptr(n,wn_get64(c+24),64u*depth)) return 2;
        n->sq[qid]=(WnQueue){.base=wn_get64(c+24),.size=(uint16_t)depth,.cq=(uint16_t)(b>>16)};
        return 0;
    case 0: /* Delete I/O SQ */
        if (!qid || qid>=WN_QUEUES || !n->sq[qid].size) return 2;
        memset(&n->sq[qid],0,sizeof n->sq[qid]); return 0;
    case 4: /* Delete I/O CQ */
        if (!qid || qid>=WN_QUEUES || !n->cq[qid].size) return 2;
        for (int i=1;i<WN_QUEUES;i++) if (n->sq[i].size && n->sq[i].cq==qid) return 0x10c;
        memset(&n->cq[qid],0,sizeof n->cq[qid]); wn_irq(n); return 0;
    case 9: case 10: /* Set/Get Features */
        switch(a&255) {
        case 7: {
            unsigned ns=(b&65535)<WN_QUEUES-2?(b&65535):WN_QUEUES-2;
            unsigned nc=(b>>16)<WN_QUEUES-2?(b>>16):WN_QUEUES-2;
            *result=c[0]==10?0x00030003u:(ns|(nc<<16)); return 0;
        }
        case 6: *result=1; return 0; /* write cache is always enabled; flush is honored */
        case 2: case 8: case 9: case 11: *result=0; return b>>16?2:0;
        default: return 2;
        }
    case 2: { /* Get Log Page: required error, SMART and firmware-slot logs */
        unsigned lid=a&255;
        uint64_t length=((((uint64_t)(b&65535)<<16)|(a>>16))+1)*4;
        if (lid<1 || lid>3 || length>WN_MAX_IO) return 2;
        uint8_t *buf=calloc(1,(size_t)length); if (!buf) return 6;
        if (lid==2 && length>=3) { buf[1]=0x2c; buf[2]=1; } /* 300 K */
        int rc=wn_prps(n,c,buf,(size_t)length,1)?4:0; free(buf); return rc;
    }
    case 8: return 0; /* Abort: commands are synchronous and already complete */
    default: return 1;
    }
}
static int wn_io(HvWinNvme *n, const uint8_t *c) {
    if (wn_get32(c+4)!=1) return 0x0b;
    if (c[0]==0) return hv_disk_flush(n->disk)?6:0;
    if (c[0]!=1 && c[0]!=2) return 1;
    if (c[0]==1 && n->disk->readonly) return 0x20;
    uint64_t lba=wn_get64(c+40), blocks=(wn_get32(c+48)&65535)+1;
    uint64_t available=n->disk->size>>n->shift;
    if (lba>available || blocks>available-lba) return 0x80;
    uint64_t bytes=blocks<<n->shift;
    if (bytes>WN_MAX_IO) return 2;
    uint8_t *buf=malloc((size_t)bytes); if (!buf) return 6;
    int rc=0;
    if (c[0]==1) {
        if (wn_prps(n,c,buf,(size_t)bytes,0)) rc=4;
        else if (hv_disk_write(n->disk,lba<<n->shift,buf,bytes)) rc=6;
        else if ((wn_get32(c+48)&(1u<<30)) && hv_disk_flush(n->disk)) rc=6;
    } else {
        if (hv_disk_read(n->disk,lba<<n->shift,buf,bytes)) rc=6;
        else if (wn_prps(n,c,buf,(size_t)bytes,1)) rc=4;
    }
    free(buf); return rc;
}
static void wn_run(HvWinNvme *n, unsigned id) {
    WnQueue *sq=&n->sq[id];
    if (!(n->csts&1) || (n->csts&2) || !sq->size || sq->cq>=WN_QUEUES) return;
    WnQueue *cq=&n->cq[sq->cq];
    for (unsigned guard=0;sq->head!=sq->tail && guard<WN_DEPTH;guard++) {
        if (!cq->size || cq->pending==cq->size) break;
        const uint8_t *p=wn_ptr(n,sq->base+64u*sq->head,64);
        uint8_t *completion=wn_ptr(n,cq->base+16u*cq->tail,16);
        if (!p || !completion) { n->csts|=2; break; }
        uint8_t cmd[64]; memcpy(cmd,p,64);
        sq->head=(uint16_t)((sq->head+1)%sq->size);
        /* Async Event Request stays outstanding until an event occurs. No
         * background health events are generated by this synchronous device. */
        if (!id && cmd[0]==12) continue;
        uint32_t result=0; int status=id?wn_io(n,cmd):wn_admin(n,cmd,&result);
        uint8_t entry[16]={0}; wn_put32(entry,result);
        wn_put32(entry+8,sq->head|(id<<16));
        wn_put32(entry+12,(wn_get32(cmd)>>16)|((uint32_t)cq->phase<<16)|((uint32_t)status<<17));
        memcpy(completion,entry,12);
        atomic_thread_fence(memory_order_release);
        memcpy(completion+12,entry+12,4);
        if (++cq->tail==cq->size) { cq->tail=0; cq->phase^=1; }
        cq->pending++;
    }
    wn_irq(n);
}
static uint32_t wn_reg(HvWinNvme *n, uint64_t off) {
    const uint64_t cap=(WN_DEPTH-1)|(1ull<<16)|(1ull<<24)|(1ull<<37);
    switch(off) {
    case 0:return (uint32_t)cap; case 4:return (uint32_t)(cap>>32);
    case 8:return 0x00010300; case 0x0c:return n->mask; case 0x10:return n->mask;
    case 0x14:return n->cc; case 0x1c:return n->csts; case 0x24:return n->aqa;
    case 0x28:return (uint32_t)n->asq; case 0x2c:return (uint32_t)(n->asq>>32);
    case 0x30:return (uint32_t)n->acq; case 0x34:return (uint32_t)(n->acq>>32);
    default:return 0;
    }
}
static uint64_t wn_read(HvPciDev *dev,int bar,uint64_t off,unsigned size) {
    HvWinNvme *n=dev->opaque; if (bar || (size!=4 && size!=8) || (off&3)) return 0;
    uint64_t v=wn_reg(n,off); if(size==8) v|=(uint64_t)wn_reg(n,off+4)<<32; return v;
}
static void wn_enable(HvWinNvme *n) {
    memset(n->sq,0,sizeof n->sq); memset(n->cq,0,sizeof n->cq); n->csts=0;
    if (!(n->cc&1)) { wn_irq(n); return; }
    unsigned sqsize=(n->aqa&4095)+1,cqsize=((n->aqa>>16)&4095)+1;
    if (((n->cc>>4)&7) || ((n->cc>>7)&15) || ((n->cc>>16)&15)!=6 || ((n->cc>>20)&15)!=4 ||
        sqsize<2 || cqsize<2 || sqsize>WN_DEPTH || cqsize>WN_DEPTH ||
        (n->asq&4095) || (n->acq&4095) || !wn_ptr(n,n->asq,sqsize*64u) || !wn_ptr(n,n->acq,cqsize*16u)) { n->csts=2; return; }
    n->sq[0]=(WnQueue){.base=n->asq,.size=(uint16_t)sqsize};
    n->cq[0]=(WnQueue){.base=n->acq,.size=(uint16_t)cqsize,.phase=1,.irq=1}; n->csts=1;
}
static void wn_write(HvPciDev *dev,int bar,uint64_t off,uint64_t v,unsigned size) {
    HvWinNvme *n=dev->opaque; if (bar || (off&3) || (size!=4 && size!=8)) return;
    if (off>=0x1000) {
        if(size!=4) return;
        unsigned id=(unsigned)((off-0x1000)/8); if(id>=WN_QUEUES) return;
        if ((off&7)==0) { if(n->sq[id].size && v<n->sq[id].size) { n->sq[id].tail=(uint16_t)v; wn_run(n,id); } }
        else {
            WnQueue *q=&n->cq[id]; if (!q->size || v>=q->size) return;
            unsigned consumed=((unsigned)v+q->size-q->head)%q->size;
            if (!consumed && q->pending==q->size) consumed=q->size;
            if(consumed>q->pending) { n->csts|=2; return; }
            q->pending=(uint16_t)(q->pending-consumed); q->head=(uint16_t)v;
            for(unsigned i=0;i<WN_QUEUES;i++) if(n->sq[i].size && n->sq[i].cq==id) wn_run(n,i);
            wn_irq(n);
        }
        return;
    }
    switch(off) {
    case 0x0c:n->mask|=(uint32_t)v;wn_irq(n);break;
    case 0x10:n->mask&=~(uint32_t)v;wn_irq(n);break;
    case 0x14:{ uint32_t old=n->cc;n->cc=(uint32_t)v;if((old^n->cc)&1) wn_enable(n);
        if((n->cc>>14)&3) { if(hv_disk_flush(n->disk)) n->csts|=2; else n->csts=(n->csts&~12u)|8u; } break; }
    case 0x24:if(!(n->cc&1)) n->aqa=(uint32_t)v;break;
    case 0x28:case 0x30:if(!(n->cc&1)) { uint64_t *p=off==0x28?&n->asq:&n->acq;*p=size==8?v:(*p&0xffffffff00000000ull)|(uint32_t)v; } break;
    case 0x2c:case 0x34:if(!(n->cc&1)) { uint64_t *p=off==0x2c?&n->asq:&n->acq;*p=(*p&0xffffffffull)|((uint64_t)(uint32_t)v<<32); } break;
    }
}
static HvWinNvme *wn_create(HvMachine *m,HvPcie *bus,HvDisk *disk,unsigned shift) {
    if(!disk || disk->fd<0 || shift<9 || shift>12 || !disk->size || (disk->size&((1ull<<shift)-1))) return NULL;
    HvWinNvme *n=calloc(1,sizeof *n); if(!n) return NULL;
    n->m=m;n->disk=disk;n->shift=shift;
    hv_pci_init(&n->pci,0x1b36,0x0010,0x01080201,0x1b36,0x0010);
    n->pci.opaque=n;n->pci.bar_read=wn_read;n->pci.bar_write=wn_write;
    hv_pci_add_bar(&n->pci,0,0x4000,1);
    if(hv_pcie_attach(bus,&n->pci)<0) {free(n);return NULL;} return n;
}
static void wn_destroy(HvWinNvme *n) { if(n) {hv_pci_set_intx(&n->pci,0);hv_disk_flush(n->disk);free(n);} }
#endif
