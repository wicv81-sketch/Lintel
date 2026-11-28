#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include "henge-windows.h"
#include "../../../devices/windows_iso_probe.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

static int probe_read(void *ctx,uint64_t offset,void *buffer,size_t bytes) {
    int fd=*(int *)ctx;uint8_t *out=buffer;
    while(bytes) {
        ssize_t n=pread(fd,out,bytes,(off_t)offset);
        if(n<0 && errno==EINTR)continue;
        if(n<=0)return -1;
        out+=n;bytes-=(size_t)n;offset+=(uint64_t)n;
    }
    return 0;
}
int henge_windows_probe_iso(const char *path,char *message,size_t capacity) {
    int rc=-1,fd=-1;struct stat st;
    const char *text="Cannot read this ISO. Check that it is fully downloaded and accessible.";
    if(path)fd=open(path,O_RDONLY);
    if(fd>=0 && !fstat(fd,&st) && S_ISREG(st.st_mode) && st.st_size>0) {
        WipReader reader={&fd,(uint64_t)st.st_size,probe_read};rc=wip_probe(&reader);
        switch(rc) {
        case WIP_ARM64:text="ARM64 EFI loader detected. This does not verify Windows Setup or device compatibility.";break;
        case WIP_X86:text="The detected EFI loader is x86/x64, not ARM64. This emulator cannot boot it. Choose a Windows ARM64 ISO; Tiny11 alone does not identify its architecture.";break;
        case WIP_UNKNOWN:text="ISO architecture could not be determined. UDF-only and El Torito-only loaders are not covered by this check. Boot compatibility remains unverified.";break;
        default:text="The ISO check was incomplete: unreadable, truncated or unsupported filesystem/EFI layout. Verify the download and share henge.log. This result alone does not block boot.";break;
        }
    }
    if(fd>=0)close(fd);
    fprintf(stderr,"winmedia: preflight=%d: %s\n",rc,text);
    if(message && capacity)snprintf(message,capacity,"%s",text);
    return rc;
}
