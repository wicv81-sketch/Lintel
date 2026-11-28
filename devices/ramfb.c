#include "ramfb.h"
#include "framebuffer_layout.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FOURCC_XR24 0x34325258u
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static void ramfb_write(void *opaque, const uint8_t *d, uint32_t size) {
    HvRamfb *r = opaque;
    if (!r || !d || size < 28) return;
    uint64_t addr = (uint64_t)rd32(d) << 32 | rd32(d + 4);
    uint32_t fourcc = rd32(d + 8), width = rd32(d + 16), height = rd32(d + 20), stride = rd32(d + 24);
    pthread_mutex_lock(&r->mu);
    r->fourcc = fourcc; r->width = width; r->height = height; r->stride = stride; r->addr = addr;
    pthread_mutex_unlock(&r->mu);
    fprintf(stderr, "ramfb: guest set %ux%u fourcc %#x stride %u at %#llx\n", width, height, fourcc, stride, (unsigned long long)addr);
}
HvRamfb *hv_ramfb_create(HvMachine *m, HvFwCfg *f) {
    if (!m || !f) { errno = EINVAL; return NULL; }
    HvRamfb *r = calloc(1, sizeof *r); if (!r) return NULL;
    int rc = pthread_mutex_init(&r->mu, NULL);
    if (rc) { free(r); errno = rc; return NULL; }
    r->m = m;
    if (hv_fwcfg_add_writable(f, "etc/ramfb", 28, ramfb_write, r) != 0) {
        pthread_mutex_destroy(&r->mu); free(r); return NULL;
    }
    return r;
}
void hv_ramfb_destroy(HvRamfb *r) {
    if (!r) return;
    pthread_mutex_destroy(&r->mu); free(r);
}
int hv_ramfb_frame(HvRamfb *r, const uint8_t **pixels, uint32_t *w, uint32_t *h, uint32_t *stride) {
    if (!r || !pixels || !w || !h || !stride) return -1;
    pthread_mutex_lock(&r->mu);
    uint64_t addr = r->addr;
    uint32_t fourcc = r->fourcc, width = r->width, height = r->height, row = r->stride;
    pthread_mutex_unlock(&r->mu);
    if (!addr || fourcc != FOURCC_XR24) return -1;
    HvRam *ram = hv_ram_lookup(r->m, addr);
    HvFramebufferLayout layout;
    if (!ram || !ram->host || hv_framebuffer_layout(addr, ram->pa, ram->size, width, height, row, &layout)) return -1;
    *pixels = ram->host + layout.offset;
    *w = width; *h = height; *stride = layout.stride; return 0;
}
