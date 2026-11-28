#include "../devices/framebuffer_layout.h"
#include <assert.h>
#include <stdio.h>
int main(void){
    HvFramebufferLayout f;
    assert(!hv_framebuffer_layout(0x40001000,0x40000000,16u<<20,800,600,3200,&f));
    assert(f.offset==4096 && f.bytes==1920000 && f.stride==3200);
    assert(!hv_framebuffer_layout(0,0,4096,16,16,0,&f) && f.stride==64);
    assert(hv_framebuffer_layout(0,0,4096,16,16,63,&f)==-1);
    assert(hv_framebuffer_layout(0,0,4096,16,16,UINT32_MAX,&f)==-1);
    assert(hv_framebuffer_layout(0,0,4096,0,16,64,&f)==-1);
    assert(hv_framebuffer_layout(0,0,UINT64_MAX,4097,1,0,&f)==-1);
    assert(hv_framebuffer_layout(0,0,UINT64_MAX,1,4097,0,&f)==-1);
    assert(hv_framebuffer_layout(9,10,100,1,1,0,&f)==-1);
    assert(hv_framebuffer_layout(99,0,100,1,1,0,&f)==-1);
    assert(hv_framebuffer_layout(UINT64_MAX-1,UINT64_MAX-1023,1024,1,1,4,&f)==-1);
    assert(hv_framebuffer_layout(0,0,UINT64_MAX,4096,4096,32768,&f)==-1);
    assert(!hv_framebuffer_layout(0,0,64u<<20,4096,4096,16384,&f));
    assert(hv_framebuffer_layout(0,0,4096,16,16,64,0)==-1);
    puts("Framebuffer layout tests passed: stride, dimensions, copy cap and overflow-safe RAM bounds");return 0;
}
