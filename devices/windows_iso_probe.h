/* Bounded ISO9660/PE architecture probe, not a full ISO validator.
 * UDF-only images and EFI loaders present only inside an El Torito FAT image
 * return UNKNOWN. Never infer an architecture from an ISO filename. */
#ifndef WINDOWS_ISO_PROBE_H
#define WINDOWS_ISO_PROBE_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#define WIP_UNKNOWN 0
#define WIP_ARM64 1
#define WIP_X86 2
#define WIP_INVALID -1
typedef struct { void *ctx; uint64_t size; int (*read)(void *,uint64_t,void *,size_t); } WipReader;
typedef struct { uint64_t offset,size; int directory; } WipExtent;
static uint32_t wip_u32(const uint8_t *p) { return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24; }
static int wip_read(WipReader *r,uint64_t off,void *buf,size_t n) {
    return off>r->size || n>r->size-off ? -1 : r->read(r->ctx,off,buf,n);
}
static int wip_extent(WipReader *r,const uint8_t *p,size_t available,WipExtent *out) {
    if(available<34 || p[0]<34 || p[0]>available || 33u+p[32]>p[0] || p[26] || p[27] || (p[25]&0x80)) return -1;
    uint64_t off=((uint64_t)wip_u32(p+2)+p[1])*2048;
    uint64_t bytes=wip_u32(p+10);
    if(off>r->size || bytes>r->size-off) return -1;
    *out=(WipExtent){off,bytes,!!(p[25]&2)};return 0;
}
static int wip_name(const uint8_t *p,unsigned length,const char *name) {
    unsigned n=0;while(n<length && p[n]!=';')n++;
    if(n && p[n-1]=='.')n--;
    if(strlen(name)!=n)return 0;
    for(unsigned i=0;i<n;i++) { unsigned c=p[i];if(c>='a' && c<='z')c-='a'-'A';if(c!=(unsigned char)name[i])return 0; }
    return 1;
}
static int wip_find(WipReader *r,WipExtent dir,const char *name,WipExtent *out) {
    if(!dir.directory || dir.size>(4u<<20))return 0;
    uint8_t sector[2048];
    for(uint64_t pos=0;pos<dir.size;pos+=2048) {
        size_t bytes=(size_t)(dir.size-pos);if(bytes>2048)bytes=2048;
        if(wip_read(r,dir.offset+pos,sector,bytes))return -1;
        for(size_t at=0;at<bytes;) {
            unsigned len=sector[at];if(!len)break;
            if(len>bytes-at || len<34)return -1;
            WipExtent entry;if(wip_extent(r,sector+at,len,&entry))return -1;
            if(wip_name(sector+at+33,sector[at+32],name)) { *out=entry;return 1; }
            at+=len;
        }
    }
    return 0;
}
static int wip_pe(WipReader *r,WipExtent file) {
    uint8_t dos[64],pe[26];
    if(file.directory || file.size<sizeof dos || wip_read(r,file.offset,dos,sizeof dos))return WIP_INVALID;
    if(dos[0]!='M' || dos[1]!='Z')return WIP_UNKNOWN;
    uint64_t at=wip_u32(dos+60);
    if(at<64 || at>file.size || sizeof pe>file.size-at)return WIP_INVALID;
    if(wip_read(r,file.offset+at,pe,sizeof pe))return WIP_INVALID;
    if(memcmp(pe,"PE\0\0",4))return WIP_UNKNOWN;
    unsigned machine=pe[4]|(unsigned)pe[5]<<8;
    if(machine==0xaa64)return WIP_ARM64;
    if(machine==0x8664 || machine==0x14c)return WIP_X86;
    return WIP_UNKNOWN;
}
static int wip_probe(WipReader *r) {
    if(r->size<17u*2048)return WIP_INVALID;
    uint8_t volume[2048];WipExtent root={0};int primary=0;
    for(unsigned lba=16;lba<80;lba++) {
        if(wip_read(r,(uint64_t)lba*2048,volume,sizeof volume))return WIP_INVALID;
        if(memcmp(volume+1,"CD001",5) || volume[6]!=1)return WIP_UNKNOWN;
        if(volume[0]==255)break;
        if(volume[0]!=1)continue;
        if((volume[128]|(unsigned)volume[129]<<8)!=2048)return WIP_UNKNOWN;
        if(wip_extent(r,volume+156,34,&root) || !root.directory)return WIP_INVALID;
        primary=1;break;
    }
    if(!primary)return WIP_UNKNOWN;
    WipExtent efi,boot,file;int rc=wip_find(r,root,"EFI",&efi);
    if(rc<=0)return rc;
    rc=wip_find(r,efi,"BOOT",&boot);if(rc<=0)return rc;
    rc=wip_find(r,boot,"BOOTAA64.EFI",&file);
    if(rc<0)return WIP_INVALID;
    if(rc>0)return wip_pe(r,file);
    rc=wip_find(r,boot,"BOOTX64.EFI",&file);
    if(rc<0)return WIP_INVALID;
    if(rc>0)return wip_pe(r,file);
    rc=wip_find(r,boot,"BOOTIA32.EFI",&file);
    return rc<0?WIP_INVALID:rc>0?wip_pe(r,file):WIP_UNKNOWN;
}
#endif
