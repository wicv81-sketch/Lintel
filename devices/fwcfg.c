#include "fwcfg.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* QEMU MMIO fw_cfg. The host MMIO callbacks receive little-endian guest
 * values; selector, DMA register and descriptor fields have big-endian bytes. */
#define FW_CFG_SIGNATURE 0x0000
#define FW_CFG_ID        0x0001
#define FW_CFG_RAM_SIZE  0x0003
#define FW_CFG_NB_CPUS   0x0005
#define FW_CFG_FILE_DIR  0x0019
#define FEATURE_TRADITIONAL 1u
#define FEATURE_DMA         2u
#define DMA_ERROR  0x01u
#define DMA_READ   0x02u
#define DMA_SKIP   0x04u
#define DMA_SELECT 0x08u
#define DMA_WRITE  0x10u

static uint32_t be32(uint32_t v) { return __builtin_bswap32(v); }
static uint16_t be16(uint16_t v) { return __builtin_bswap16(v); }

/* Build before replacing: allocation failure must leave the old directory
 * and its entries readable. Caller owns f->mu. */
static int rebuild_dir(HvFwCfg *f) {
    uint32_t bytes = 4 + 64u * (uint32_t)f->nfiles;
    uint8_t *dir = calloc(1, bytes);
    if (!dir) return -1;
    uint32_t n = be32((uint32_t)f->nfiles);
    memcpy(dir, &n, 4);
    for (int i = 0; i < f->nfiles; i++) {
        uint8_t *e = dir + 4 + 64 * i;
        uint32_t size = be32(f->files[i].size);
        uint16_t select = be16((uint16_t)(HV_FWCFG_FILE_FIRST + i));
        memcpy(e, &size, 4); memcpy(e + 4, &select, 2);
        memcpy(e + 8, f->files[i].name, 56);
    }
    free(f->dir); f->dir = dir; f->dir_size = bytes;
    return 0;
}

static uint32_t item(HvFwCfg *f, uint16_t sel, const uint8_t **p, uint8_t *tmp) {
    switch (sel) {
    case FW_CFG_SIGNATURE: memcpy(tmp, "QEMU", 4); *p = tmp; return 4;
    case FW_CFG_ID: {
        uint32_t v = FEATURE_TRADITIONAL | FEATURE_DMA;
        memcpy(tmp, &v, 4); *p = tmp; return 4;
    }
    case FW_CFG_RAM_SIZE: memcpy(tmp, &f->ram_size, 8); *p = tmp; return 8;
    case FW_CFG_NB_CPUS: memcpy(tmp, &f->nb_cpus, 2); *p = tmp; return 2;
    case FW_CFG_FILE_DIR: *p = f->dir; return f->dir_size;
    default:
        if (sel >= HV_FWCFG_FILE_FIRST && sel < HV_FWCFG_FILE_FIRST + f->nfiles) {
            *p = f->files[sel - HV_FWCFG_FILE_FIRST].data;
            return f->files[sel - HV_FWCFG_FILE_FIRST].size;
        }
        return 0;
    }
}
static void advance(HvFwCfg *f, uint32_t n) {
    f->pos = n > UINT32_MAX - f->pos ? UINT32_MAX : f->pos + n;
}
static uint8_t next_byte(HvFwCfg *f) {
    uint8_t tmp[8]; const uint8_t *p = NULL;
    uint32_t n = item(f, f->sel, &p, tmp);
    uint8_t v = f->pos < n ? p[f->pos] : 0;
    advance(f, 1); return v;
}
static int access_size(unsigned size) { return size == 1 || size == 2 || size == 4 || size == 8; }
static uint64_t read_locked(HvFwCfg *f, uint64_t off, unsigned size) {
    if (!access_size(size)) return 0;
    if (off < 8 && size <= 8 - off) {
        uint64_t v = 0;
        for (unsigned i = 0; i < size; i++) v |= (uint64_t)next_byte(f) << (8 * i);
        return v;
    }
    if (off >= 0x10 && off < 0x18 && size <= 0x18 - off) {
        const uint8_t signature[8] = {'Q','E','M','U',' ','C','F','G'};
        uint64_t v = 0;
        for (unsigned i = 0; i < size; i++) v |= (uint64_t)signature[off - 0x10 + i] << (8 * i);
        return v;
    }
    return 0;
}
static uint64_t fwcfg_read(void *opaque, uint64_t off, unsigned size) {
    HvFwCfg *f = opaque;
    pthread_mutex_lock(&f->mu); uint64_t v = read_locked(f, off, size); pthread_mutex_unlock(&f->mu);
    return v;
}

/* Neither a wrapping guest address nor a wrapping region end can turn an
 * out-of-range transfer into a host pointer. Never DMA-write read-only RAM. */
static uint8_t *guest_range(HvFwCfg *f, uint64_t pa, uint32_t bytes, int writing) {
    if (bytes && pa > UINT64_MAX - (bytes - 1u)) return NULL;
    HvRam *r = hv_ram_lookup(f->m, pa);
    if (!r || !r->host || pa < r->pa || (writing && r->readonly)) return NULL;
    uint64_t offset = pa - r->pa;
    if (offset > r->size || bytes > r->size - offset || offset > SIZE_MAX || bytes > SIZE_MAX - (size_t)offset) return NULL;
    return r->host + (size_t)offset;
}
static void invalidate_range(HvFwCfg *f, uint64_t pa, uint32_t bytes) {
    if (!bytes) return;
    /* 4 KiB steps also cover every translated-code page on the 16 KiB host
     * tracking granularity. guest_range already rejected address wrap. */
    uint64_t page = pa & ~UINT64_C(4095), last = (pa + (bytes - 1u)) & ~UINT64_C(4095);
    for (;;) { hv_invalidate_code(f->m, page); if (page == last) break; page += 4096; }
}
static void dma_run(HvFwCfg *f, uint64_t desc_pa) {
    uint8_t *d = guest_range(f, desc_pa, 16, 1);
    if (!d) return;
    uint32_t control, length; uint64_t addr;
    memcpy(&control, d, 4); memcpy(&length, d + 4, 4); memcpy(&addr, d + 8, 8);
    control = be32(control); length = be32(length); addr = __builtin_bswap64(addr);
    if (control & DMA_SELECT) { f->sel = (uint16_t)(control >> 16); f->pos = 0; }
    uint32_t err = 0;
    /* QEMU specifies READ > WRITE > SKIP priority when flags are combined. */
    if (control & DMA_READ) {
        uint8_t *dst = length ? guest_range(f, addr, length, 1) : NULL;
        if (length && !dst) err = DMA_ERROR;
        else if (length) {
            uint8_t tmp[8]; const uint8_t *p = NULL;
            uint32_t n = item(f, f->sel, &p, tmp);
            uint32_t count = f->pos < n ? n - f->pos : 0;
            if (count > length) count = length;
            if (count) memcpy(dst, p + f->pos, count);
            if (length > count) memset(dst + count, 0, length - count);
            advance(f, length); invalidate_range(f, addr, length);
        }
    } else if (control & DMA_WRITE) {
        HvFwCfgFile *wf = NULL;
        if (f->sel >= HV_FWCFG_FILE_FIRST && f->sel < HV_FWCFG_FILE_FIRST + f->nfiles)
            wf = &f->files[f->sel - HV_FWCFG_FILE_FIRST];
        uint8_t *src = length ? guest_range(f, addr, length, 0) : NULL;
        if (!wf || !wf->on_write || (length && !src) || f->pos > wf->size || length > wf->size - f->pos) err = DMA_ERROR;
        else {
            if (length) memcpy(wf->data + f->pos, src, length);
            advance(f, length); wf->on_write(wf->opaque, wf->data, wf->size);
        }
    } else if (control & DMA_SKIP) advance(f, length);
    uint32_t done = be32(err); memcpy(d, &done, 4);
    invalidate_range(f, desc_pa, 4);
}
static void fwcfg_write(void *opaque, uint64_t off, uint64_t v, unsigned size) {
    HvFwCfg *f = opaque;
    pthread_mutex_lock(&f->mu);
    if (off == 0x08 && (size == 1 || size == 2 || size == 4)) {
        f->sel = size == 1 ? (uint16_t)v : size == 2 ? be16((uint16_t)v) : be16((uint16_t)(v >> 16));
        f->pos = 0;
    } else if (off == 0x10 && size == 8) {
        f->dma_addr = 0; dma_run(f, __builtin_bswap64(v));
    } else if (off == 0x10 && size == 4) {
        f->dma_addr = (uint64_t)be32((uint32_t)v) << 32;
    } else if (off == 0x14 && size == 4) {
        uint64_t pa = (f->dma_addr & UINT64_C(0xffffffff00000000)) | be32((uint32_t)v);
        f->dma_addr = 0; dma_run(f, pa);
    }
    pthread_mutex_unlock(&f->mu);
}

static int add_file_locked(HvFwCfg *f, const char *name, const void *data, uint32_t size) {
    if (!name || !*name || strlen(name) > 55 || (size && !data)) { errno = EINVAL; return -1; }
    if (f->nfiles >= HV_FWCFG_MAX_FILES) { errno = ENOSPC; return -1; }
    for (int i = 0; i < f->nfiles; i++) if (!strcmp(name, f->files[i].name)) { errno = EEXIST; return -1; }
    uint8_t *copy = malloc(size ? size : 1);
    if (!copy) return -1;
    if (size) memcpy(copy, data, size);
    HvFwCfgFile *x = &f->files[f->nfiles]; memset(x, 0, sizeof *x);
    memcpy(x->name, name, strlen(name) + 1); x->data = copy; x->size = size; f->nfiles++;
    if (rebuild_dir(f)) { f->nfiles--; free(copy); memset(x, 0, sizeof *x); return -1; }
    return 0;
}
int hv_fwcfg_add_file(HvFwCfg *f, const char *name, const void *data, uint32_t size) {
    if (!f) { errno = EINVAL; return -1; }
    pthread_mutex_lock(&f->mu); int rc = add_file_locked(f, name, data, size); pthread_mutex_unlock(&f->mu); return rc;
}
int hv_fwcfg_add_writable(HvFwCfg *f, const char *name, uint32_t size,
                          void (*on_write)(void *, const uint8_t *, uint32_t), void *opaque) {
    if (!f || !on_write) { errno = EINVAL; return -1; }
    uint8_t *zero = calloc(1, size ? size : 1); if (!zero) return -1;
    pthread_mutex_lock(&f->mu);
    int rc = add_file_locked(f, name, zero, size);
    if (!rc) { f->files[f->nfiles - 1].on_write = on_write; f->files[f->nfiles - 1].opaque = opaque; }
    pthread_mutex_unlock(&f->mu); free(zero); return rc;
}
HvFwCfg *hv_fwcfg_create(HvMachine *m, uint64_t pa, uint64_t ram_size, int ncpus) {
    if (!m || ncpus < 1 || ncpus > UINT16_MAX || pa > UINT64_MAX - 0x17) { errno = EINVAL; return NULL; }
    HvFwCfg *f = calloc(1, sizeof *f); if (!f) return NULL;
    int rc = pthread_mutex_init(&f->mu, NULL);
    if (rc) { free(f); errno = rc; return NULL; }
    f->m = m; f->ram_size = ram_size; f->nb_cpus = (uint16_t)ncpus;
    if (rebuild_dir(f) || hv_machine_add_mmio(m, pa, 0x18, f, fwcfg_read, fwcfg_write, "fw_cfg")) {
        hv_fwcfg_destroy(f); return NULL;
    }
    return f;
}
void hv_fwcfg_destroy(HvFwCfg *f) {
    if (!f) return;
    /* The VM owner must stop CPUs/callbacks before destroying the device. */
    for (int i = 0; i < f->nfiles; i++) free(f->files[i].data);
    free(f->dir); pthread_mutex_destroy(&f->mu); free(f);
}
