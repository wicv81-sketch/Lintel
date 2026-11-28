#include "../devices/windows_iso_probe.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#define IMAGE_SIZE (64u * 2048)
static uint8_t original[IMAGE_SIZE], image[IMAGE_SIZE];
static uint32_t seed = 0x4c696e74;
static uint32_t random32(void) { seed = seed * 1664525u + 1013904223u; return seed; }
static void put32(uint8_t *p, uint32_t v) { for (unsigned i=0; i<4; i++) p[i]=(uint8_t)(v>>(8*i)); }
static void entry(uint8_t *p, unsigned lba, unsigned size, int directory, const char *name) {
    unsigned n=(unsigned)strlen(name); p[0]=(uint8_t)((33+n+1)&~1u);
    put32(p+2,lba); put32(p+10,size); p[25]=directory?2:0; p[32]=(uint8_t)n; memcpy(p+33,name,n);
}
static void fixture(int arm) {
    memset(original,0,sizeof original); uint8_t *p=original+16*2048;
    p[0]=1; memcpy(p+1,"CD001",5); p[6]=1; p[129]=8;
    p+=156; p[0]=34; put32(p+2,20); put32(p+10,2048); p[25]=2; p[32]=1;
    entry(original+20*2048,21,2048,1,"EFI"); entry(original+21*2048,22,2048,1,"BOOT");
    entry(original+22*2048,23,512,0,arm?"BOOTAA64.EFI;1":"BOOTX64.EFI;1");
    p=original+23*2048; p[0]='M'; p[1]='Z'; put32(p+60,128); memcpy(p+128,"PE\0\0",4);
    p[132]=0x64; p[133]=arm?0xaa:0x86;
}
typedef struct { size_t size, bytes, reads, fail_at; } Memory;
static int read_image(void *ctx, uint64_t offset, void *out, size_t count) {
    Memory *m=ctx;
    /* The production range guard must reject these BEFORE calling us. */
    assert(offset<=m->size && count<=m->size-offset && count<=2048);
    m->reads++; m->bytes+=count; assert(m->bytes<=(32u<<20));
    if(m->fail_at && m->reads==m->fail_at) return -1;
    memcpy(out,image+(size_t)offset,count); return 0;
}
int main(void) {
    unsigned outcomes[4]={0};
    for(unsigned trial=0; trial<20000; trial++) {
        fixture(trial&1); memcpy(image,original,sizeof image);
        Memory m={.size=sizeof image};
        if(trial%5) {
            static const unsigned zones[]={16,20,21,22,23};
            unsigned changes=1+random32()%12;
            for(unsigned j=0;j<changes;j++) {
                unsigned at=zones[random32()%5]*2048+(random32()%256);
                image[at]^=(uint8_t)(1u<<(random32()%8));
            }
            if(trial%3==0) m.size=random32()%(IMAGE_SIZE+1);
            if(trial%7==0) m.fail_at=1+random32()%8;
            if(trial%257==0) for(unsigned j=0;j<sizeof image;j++) image[j]=(uint8_t)random32();
        }
        WipReader r={&m,m.size,read_image}; int result=wip_probe(&r);
        assert(result>=-1 && result<=2); outcomes[result+1]++;
    }
    for(unsigned i=0;i<4;i++) assert(outcomes[i]);
    printf("ISO stress tests passed: 20000 deterministic mutations/truncations/read faults (invalid=%u unknown=%u ARM64=%u x86=%u)\n",outcomes[0],outcomes[1],outcomes[2],outcomes[3]);
    return 0;
}
