#ifndef HV_FRAMEBUFFER_LAYOUT_H
#define HV_FRAMEBUFFER_LAYOUT_H
#include <stdint.h>
typedef struct { uint64_t offset,bytes; uint32_t stride; } HvFramebufferLayout;
/* Checked 32-bit-pixel layout. Never form overflowing end addresses or
 * allow a guest-controlled stride to request an unbounded host copy. */
static inline int hv_framebuffer_layout(uint64_t addr,uint64_t base,uint64_t size,
    uint32_t width,uint32_t height,uint32_t stride,HvFramebufferLayout *out) {
    if(!out || !width || !height || width>4096 || height>4096 || addr<base)return -1;
    uint32_t row=stride?stride:width*4;
    if(row<width*4)return -1;
    uint64_t offset=addr-base,bytes=(uint64_t)row*height;
    if(bytes>64u*1024*1024 || offset>size || bytes>size-offset)return -1;
    *out=(HvFramebufferLayout){offset,bytes,row};return 0;
}
#endif
