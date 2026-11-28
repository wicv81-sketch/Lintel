#ifndef LINTEL_FWCFG_TEST_PLATFORM_H
#define LINTEL_FWCFG_TEST_PLATFORM_H
#include <stddef.h>
#include <stdint.h>
/* Only memory/MMIO backends are mocked; fwcfg.c and ramfb.c compile intact. */
typedef struct { uint64_t pa,size; uint8_t *host; int readonly; } HvRam;
typedef struct {
    HvRam ram[4]; int nram,mmio_fail;
    unsigned invalidations;
    uint64_t invalidated[128];
    void *mmio;
    uint64_t (*read)(void *,uint64_t,unsigned);
    void (*write)(void *,uint64_t,uint64_t,unsigned);
} HvMachine;
static HvRam *hv_ram_lookup(HvMachine *m,uint64_t pa) {
    for(int i=0;i<m->nram;i++) if(pa>=m->ram[i].pa && pa-m->ram[i].pa<m->ram[i].size) return &m->ram[i];
    return NULL;
}
static int hv_machine_add_mmio(HvMachine *m,uint64_t pa,uint64_t size,void *opaque,
                               uint64_t (*read)(void *,uint64_t,unsigned),
                               void (*write)(void *,uint64_t,uint64_t,unsigned),const char *name) {
    (void)pa;(void)size;(void)name;
    if(m->mmio_fail) return -1;
    m->mmio=opaque;m->read=read;m->write=write;return 0;
}
static void hv_invalidate_code(HvMachine *m,uint64_t pa) {
    if(m->invalidations<128)m->invalidated[m->invalidations]=pa;
    m->invalidations++;
}
#endif
