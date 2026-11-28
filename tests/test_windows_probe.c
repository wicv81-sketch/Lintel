#define _POSIX_C_SOURCE 200809L
#include "../ios/Henge/Native/henge-windows-probe.c"
#include <assert.h>
#include <stdlib.h>
static uint8_t image[64*2048];
static void put32(uint8_t *p,uint32_t v){for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(v>>(8*i));}
static unsigned record(uint8_t *p,unsigned lba,unsigned bytes,int dir,const char *name){
    unsigned n=(unsigned)strlen(name);unsigned len=(33+n+1)&~1u;
    p[0]=(uint8_t)len;put32(p+2,lba);put32(p+10,bytes);p[25]=dir?2:0;p[32]=(uint8_t)n;memcpy(p+33,name,n);return len;
}
static void loader(unsigned lba,unsigned machine){
    uint8_t *p=image+2048*lba;p[0]='M';p[1]='Z';put32(p+60,128);
    memcpy(p+128,"PE\0\0",4);p[132]=(uint8_t)machine;p[133]=(uint8_t)(machine>>8);
}
static void fixture(const char *name,unsigned machine){
    memset(image,0,sizeof image);uint8_t *p=image+16*2048;p[0]=1;memcpy(p+1,"CD001",5);p[6]=1;p[129]=8;
    uint8_t *r=p+156;r[0]=34;put32(r+2,20);put32(r+10,2048);r[25]=2;r[32]=1;
    record(image+20*2048,21,2048,1,"EFI");record(image+21*2048,22,2048,1,"BOOT");
    record(image+22*2048,23,512,0,name);loader(23,machine);
}
static int probe(int fd,const char *path,size_t bytes){
    assert(ftruncate(fd,0)==0);assert(pwrite(fd,image,bytes,0)==(ssize_t)bytes);
    char message[512];int rc=henge_windows_probe_iso(path,message,sizeof message);assert(message[0]);return rc;
}
int main(void){
    char path[]="/tmp/lintel-probe-XXXXXX";int fd=mkstemp(path);assert(fd>=0);
    fixture("BOOTAA64.EFI;1",0xaa64);assert(probe(fd,path,sizeof image)==1);
    fixture("BOOTX64.EFI;1",0x8664);assert(probe(fd,path,sizeof image)==2);
    fixture("BOOTIA32.EFI;1",0x14c);assert(probe(fd,path,sizeof image)==2);
    fixture("BOOTAA64.EFI;1",0x8664);assert(probe(fd,path,sizeof image)==2);
    fixture("BOOTAA64.EFI;1",0xa641);assert(probe(fd,path,sizeof image)==0);
    fixture("BOOTX64.EFI;1",0x8664);
    unsigned len=image[22*2048];record(image+22*2048+len,24,512,0,"BOOTAA64.EFI;1");loader(24,0xaa64);
    assert(probe(fd,path,sizeof image)==1);
    fixture("bootaa64.efi;1",0xaa64);assert(probe(fd,path,sizeof image)==1);
    fixture("BOOTAA64.EFI;1",0xaa64);memcpy(image+16*2048+1,"NSR02",5);assert(probe(fd,path,sizeof image)==0);
    fixture("BOOTAA64.EFI;1",0xaa64);image[20*2048]=0;assert(probe(fd,path,sizeof image)==0);
    fixture("BOOTAA64.EFI;1",0xaa64);image[20*2048]=1;assert(probe(fd,path,sizeof image)==-1);
    fixture("BOOTAA64.EFI;1",0xaa64);put32(image+23*2048+60,UINT32_MAX);assert(probe(fd,path,sizeof image)==-1);
    fixture("BOOTAA64.EFI;1",0xaa64);put32(image+16*2048+156+2,UINT32_MAX);assert(probe(fd,path,sizeof image)==-1);
    fixture("BOOTAA64.EFI;1",0xaa64);assert(probe(fd,path,16*2048)==-1);
    assert(henge_windows_probe_iso("/nonexistent/lintel.iso",NULL,0)==-1);
    close(fd);unlink(path);puts("ISO preflight tests passed: native file reader, ARM64/x86 PE headers, unknown/UDF and malformed input");
    return 0;
}
