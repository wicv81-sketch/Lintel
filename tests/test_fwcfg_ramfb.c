#define HV_FWCFG_TEST
#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void *allocations[128];
static unsigned live,attempt,fail_at;
static int mutex_fail;
static void *track(void *p) {
    if(!p)return NULL;
    for(unsigned i=0;i<128;i++)if(!allocations[i]){allocations[i]=p;live++;return p;}
    abort();
}
static void *test_malloc(size_t n){if(++attempt==fail_at){errno=ENOMEM;return NULL;}return track(malloc(n));}
static void *test_calloc(size_t n,size_t size){if(++attempt==fail_at){errno=ENOMEM;return NULL;}return track(calloc(n,size));}
static void test_free(void *p){
    if(!p)return;
    for(unsigned i=0;i<128;i++)if(allocations[i]==p){allocations[i]=NULL;assert(live);live--;free(p);return;}
    assert(!"free of untracked allocation");
}
static int test_mutex_init(pthread_mutex_t *mu,const pthread_mutexattr_t *a){return mutex_fail?ENOMEM:pthread_mutex_init(mu,a);}
#define malloc test_malloc
#define calloc test_calloc
#define free test_free
#define pthread_mutex_init test_mutex_init
#include "../devices/fwcfg.c"
#include "../devices/ramfb.c"
#undef malloc
#undef calloc
#undef free
#undef pthread_mutex_init

#define BASE UINT64_C(0x40000000)
#define DESC (BASE+0x100)
static struct { uint8_t before[64],bytes[65536],after[64]; } memory;
static uint8_t high[128];
static HvMachine machine;
static unsigned writes;
static void p32(uint8_t *p,uint32_t n){for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(n>>(24-8*i));}
static void p64(uint8_t *p,uint64_t n){p32(p,(uint32_t)(n>>32));p32(p+4,(uint32_t)n);}
static uint32_t g32(const uint8_t *p){return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3];}
static uint32_t issue(HvFwCfg *f,uint64_t desc,uint32_t flags,uint32_t length,uint64_t addr){
    assert(desc>=BASE && desc-BASE<=sizeof memory.bytes-16);
    uint8_t *d=memory.bytes+(size_t)(desc-BASE);p32(d,flags);p32(d+4,length);p64(d+8,addr);
    fwcfg_write(f,0x10,__builtin_bswap64(desc),8);return g32(d);
}
static void changed(void *opaque,const uint8_t *data,uint32_t n){(void)opaque;assert(data && n==4);writes++;}
static HvFwCfg *device(void){attempt=fail_at=0;HvFwCfg *f=hv_fwcfg_create(&machine,0x9002000,sizeof memory.bytes,2);assert(f);return f;}
static void fault_after(unsigned n){attempt=0;fail_at=n;}
static void clear_fault(void){attempt=fail_at=0;mutex_fail=0;}
static void allocation_tests(void){
    for(unsigned n=1;n<=2;n++){fault_after(n);assert(!hv_fwcfg_create(&machine,0x9002000,65536,2));assert(!live);clear_fault();}
    mutex_fail=1;assert(!hv_fwcfg_create(&machine,0x9002000,65536,2));clear_fault();assert(!live);
    machine.mmio_fail=1;assert(!hv_fwcfg_create(&machine,0x9002000,65536,2));machine.mmio_fail=0;assert(!live);
    assert(!hv_fwcfg_create(NULL,0,1,1));assert(!hv_fwcfg_create(&machine,UINT64_MAX,1,1));
    assert(!hv_fwcfg_create(&machine,0,1,0));assert(!live);
    HvFwCfg *f=device();assert(!hv_fwcfg_add_file(f,"kept","KEEP",4));
    for(unsigned n=1;n<=2;n++){
        uint8_t *dir=f->dir;unsigned count=f->nfiles,baseline=live;
        fault_after(n);assert(hv_fwcfg_add_file(f,"failed","BAD!",4)==-1);clear_fault();
        assert(f->dir==dir && (unsigned)f->nfiles==count && live==baseline && !memcmp(f->files[0].data,"KEEP",4));
    }
    for(unsigned n=1;n<=3;n++){
        uint8_t *dir=f->dir;unsigned baseline=live;
        fault_after(n);assert(hv_fwcfg_add_writable(f,"failed-rw",4,changed,NULL)==-1);clear_fault();
        assert(f->dir==dir && f->nfiles==1 && live==baseline);
    }
    assert(hv_fwcfg_add_file(f,NULL,"x",1)==-1);assert(hv_fwcfg_add_file(f,"",NULL,0)==-1);
    assert(hv_fwcfg_add_file(f,"bad",NULL,4)==-1);assert(hv_fwcfg_add_file(f,"kept","other",4)==-1);
    assert(hv_fwcfg_add_writable(f,"bad",4,NULL,NULL)==-1);
    char too_long[57];memset(too_long,'x',56);too_long[56]=0;assert(hv_fwcfg_add_file(f,too_long,NULL,0)==-1);
    assert(!hv_fwcfg_add_file(f,"empty",NULL,0));assert(f->nfiles==2 && g32(f->dir)==2);
    for(unsigned i=2;i<HV_FWCFG_MAX_FILES;i++){char name[32];snprintf(name,sizeof name,"file-%u",i);assert(!hv_fwcfg_add_file(f,name,"x",1));}
    assert(hv_fwcfg_add_file(f,"full","x",1)==-1);hv_fwcfg_destroy(f);assert(!live);
}
static void dma_tests(void){
    HvFwCfg *f=device();assert(!hv_fwcfg_add_writable(f,"rw",4,changed,NULL));
    assert(f->dir_size==68 && g32(f->dir)==1 && g32(f->dir+4)==4 && !strcmp((char*)f->dir+12,"rw"));
    const uint8_t signature[8]={'Q','E','M','U',' ','C','F','G'};
    for(unsigned size=1;size<=8;size*=2)for(unsigned off=0;off+size<=8;off++){
        uint64_t expected=0;for(unsigned i=0;i<size;i++)expected|=(uint64_t)signature[off+i]<<(8*i);
        assert(fwcfg_read(f,0x10+off,size)==expected);
    }
    unsigned sizes[]={0,1,2,3,4,7,8,9,16,UINT32_MAX};
    for(unsigned off=0;off<32;off++)for(unsigned i=0;i<sizeof sizes/sizeof *sizes;i++)(void)fwcfg_read(f,off,sizes[i]);
    fwcfg_write(f,8,be16(FW_CFG_SIGNATURE),2);assert(fwcfg_read(f,0,4)==UINT64_C(0x554d4551));
    assert(!issue(f,DESC,DMA_SELECT|DMA_READ,12,BASE+0x600));assert(!memcmp(memory.bytes+0x600,"QEMU",4));
    for(unsigned i=4;i<12;i++)assert(memory.bytes[0x600+i]==0);
    assert(!issue(f,DESC,DMA_SELECT|DMA_SKIP,UINT32_MAX-1,0));assert(f->pos==UINT32_MAX-1);
    assert(!issue(f,DESC,DMA_SKIP,8,0));assert(f->pos==UINT32_MAX && fwcfg_read(f,0,1)==0 && f->pos==UINT32_MAX);
    f->sel=HV_FWCFG_FILE_FIRST;f->pos=UINT32_MAX-1;memcpy(memory.bytes+0x600,"DATA",4);
    assert(issue(f,DESC,DMA_WRITE,4,BASE+0x600)==DMA_ERROR && !writes);
    assert(!memcmp(f->files[0].data,"\0\0\0\0",4));
    assert(!issue(f,DESC,(HV_FWCFG_FILE_FIRST<<16)|DMA_SELECT|DMA_WRITE,4,BASE+0x600));
    assert(writes==1 && !memcmp(f->files[0].data,"DATA",4));
    assert(issue(f,DESC,DMA_WRITE,1,BASE+0x600)==DMA_ERROR && writes==1);
    assert(!issue(f,DESC,DMA_SELECT|DMA_READ|DMA_WRITE|DMA_SKIP,4,BASE+0x700));
    assert(!memcmp(memory.bytes+0x700,"QEMU",4) && writes==1 && f->pos==4);
    assert(!issue(f,DESC,(HV_FWCFG_FILE_FIRST<<16)|DMA_SELECT|DMA_WRITE|DMA_SKIP,4,BASE+0x600));assert(writes==2 && f->pos==4);
    assert(!issue(f,DESC,DMA_READ,0,UINT64_MAX));
    assert(issue(f,DESC,DMA_SELECT|DMA_READ,20,BASE+sizeof memory.bytes-4)==DMA_ERROR);
    machine.ram[1]=(HvRam){.pa=UINT64_MAX-63,.size=32,.host=high+32};machine.nram=2;
    memset(high,0x55,sizeof high);
    assert(issue(f,DESC,DMA_SELECT|DMA_READ,64,UINT64_MAX-47)==DMA_ERROR);
    for(unsigned i=0;i<sizeof high;i++)assert(high[i]==0x55);
    machine.ram[1]=(HvRam){.pa=UINT64_MAX-7,.size=4,.host=high+32};p32(high+32,DMA_SELECT);
    fwcfg_write(f,0x10,__builtin_bswap64(UINT64_MAX-7),8);assert(g32(high+32)==DMA_SELECT);
    machine.ram[1]=(HvRam){.pa=BASE+0x20000,.size=32,.host=high,.readonly=1};memcpy(high,"READ",4);
    assert(issue(f,DESC,DMA_SELECT|DMA_READ,4,BASE+0x20000)==DMA_ERROR);
    assert(!issue(f,DESC,(HV_FWCFG_FILE_FIRST<<16)|DMA_SELECT|DMA_WRITE,4,BASE+0x20000));assert(!memcmp(f->files[0].data,"READ",4));
    p32(memory.bytes+0x100,DMA_SELECT);machine.ram[0].readonly=1;
    fwcfg_write(f,0x10,__builtin_bswap64(DESC),8);assert(g32(memory.bytes+0x100)==DMA_SELECT);machine.ram[0].readonly=0;
    /* Consecutive low-half-only writes must not retain old address bits. */
    p32(memory.bytes+0x100,DMA_SELECT);p32(memory.bytes+0x104,0);p64(memory.bytes+0x108,0);
    p32(memory.bytes+0x200,DMA_SELECT);p32(memory.bytes+0x204,0);p64(memory.bytes+0x208,0);
    fwcfg_write(f,0x14,be32((uint32_t)(BASE+0x100)),4);assert(!f->dma_addr);
    fwcfg_write(f,0x14,be32((uint32_t)(BASE+0x200)),4);assert(!g32(memory.bytes+0x200) && !f->dma_addr);
    fwcfg_write(f,0x10,be32(1),4);fwcfg_write(f,0x14,be32(0x100),4);assert(!f->dma_addr);
    p32(memory.bytes+0x100,DMA_SELECT);fwcfg_write(f,0x14,be32((uint32_t)DESC),4);assert(!g32(memory.bytes+0x100));
    machine.invalidations=0;
    assert(!issue(f,DESC,DMA_SELECT|DMA_READ,16384,BASE+0x3ff0));
    int first=0,last=0,status=0;
    for(unsigned i=0;i<machine.invalidations && i<128;i++){
        first|=machine.invalidated[i]==BASE+0x3000;last|=machine.invalidated[i]==BASE+0x7000;status|=machine.invalidated[i]==BASE;
    }
    assert(first && last && status);hv_fwcfg_destroy(f);assert(!live);
}
static void configuration(uint8_t *d,int b){memset(d,0,28);p64(d,BASE+(b?8192:4096));p32(d+8,FOURCC_XR24);p32(d+16,b?8:16);p32(d+20,b?8:4);p32(d+24,b?32:64);}
static void *configure_frames(void *arg){uint8_t d[28];for(unsigned i=0;i<2000;i++){configuration(d,i&1);ramfb_write(arg,d,28);}return NULL;}
static void framebuffer_tests(void){
    HvFwCfg *f=device();unsigned baseline=live;
    for(unsigned n=1;n<=4;n++){
        fault_after(n);assert(!hv_ramfb_create(&machine,f));clear_fault();assert(live==baseline && !f->nfiles);
    }
    mutex_fail=1;assert(!hv_ramfb_create(&machine,f));clear_fault();assert(live==baseline);
    HvRamfb *r=hv_ramfb_create(&machine,f);assert(r);
    const uint8_t *pixels;uint32_t w,h,stride;assert(hv_ramfb_frame(r,&pixels,&w,&h,&stride)==-1);
    uint8_t d[28];configuration(d,0);ramfb_write(r,d,28);
    pthread_t writer;assert(!pthread_create(&writer,NULL,configure_frames,r));
    for(unsigned i=0;i<20000;i++){
        assert(!hv_ramfb_frame(r,&pixels,&w,&h,&stride));
        assert((pixels==memory.bytes+4096 && w==16 && h==4 && stride==64)||(pixels==memory.bytes+8192 && w==8 && h==8 && stride==32));
    }
    assert(!pthread_join(writer,NULL));
    configuration(d,0);p64(d,UINT64_MAX-3);ramfb_write(r,d,28);assert(hv_ramfb_frame(r,&pixels,&w,&h,&stride)==-1);
    configuration(d,0);p32(d+16,UINT32_MAX);ramfb_write(r,d,28);assert(hv_ramfb_frame(r,&pixels,&w,&h,&stride)==-1);
    hv_fwcfg_destroy(f);hv_ramfb_destroy(r);assert(!live);
}
int main(void){
    memset(&memory,0xa5,sizeof memory);memset(memory.bytes,0,sizeof memory.bytes);
    machine.ram[0]=(HvRam){.pa=BASE,.size=sizeof memory.bytes,.host=memory.bytes};machine.nram=1;
    allocation_tests();dma_tests();framebuffer_tests();
    for(unsigned i=0;i<64;i++)assert(memory.before[i]==0xa5 && memory.after[i]==0xa5);
    puts("Firmware/display tests passed: DMA overflow/protection, cursor saturation, register endianness/reset, full-range invalidation, allocation rollback, and 20000 coherent frame reads during 2000 configuration updates (mock RAM/MMIO backends)");
    return 0;
}
