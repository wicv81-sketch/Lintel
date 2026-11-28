#ifndef HENGEVM_FWCFG_H
#define HENGEVM_FWCFG_H

#include <stddef.h>
#include <stdint.h>

#include <pthread.h>
#ifdef HV_FWCFG_TEST
#include "../tests/fwcfg_test_platform.h"
#else
#include "machine.h"
#endif

/* QEMU ARM virt fw_cfg MMIO: data +0, BE 16-bit selector +8,
 * BE DMA address +16; standard items and named firmware files.
 * Portable unit tests do not verify real EDK2/Windows compatibility. */
#define HV_FWCFG_MAX_FILES 16
#define HV_FWCFG_FILE_FIRST 0x20

typedef struct HvFwCfgFile {
    char name[56];
    uint8_t *data; /* owned: copied in by hv_fwcfg_add_file */
    uint32_t size;
    void (*on_write)(void *opaque, const uint8_t *data, uint32_t size); /* set: the guest may DMA-write the file */
    void *opaque;
} HvFwCfgFile;

typedef struct HvFwCfg {
    HvMachine *m;
    pthread_mutex_t mu; /* serializes register state, DMA and file publication */
    uint16_t sel;
    uint32_t pos;     /* offset in the selected item */
    uint64_t dma_addr; /* the two 32 bit halves written so far (big endian register) */
    uint64_t ram_size;
    uint16_t nb_cpus;
    HvFwCfgFile files[HV_FWCFG_MAX_FILES];
    int nfiles;
    uint8_t *dir;     /* the FILE_DIR item, rebuilt when a file is added */
    uint32_t dir_size;
} HvFwCfg;

HvFwCfg *hv_fwcfg_create(HvMachine *m, uint64_t pa, uint64_t ram_size, int ncpus);
/* Adds a unique, nonempty name (at most 55 characters), copying size bytes.
 * Returns -1 on invalid input, duplicates, full directory or allocation failure;
 * a failed add preserves the previous directory and files. */
int hv_fwcfg_add_file(HvFwCfg *f, const char *name, const void *data, uint32_t size);
/* Writable DMA file. Non-NULL on_write receives the whole file after a write,
 * under the device mutex: callbacks must not reenter fw_cfg APIs. */
int hv_fwcfg_add_writable(HvFwCfg *f, const char *name, uint32_t size, void (*on_write)(void *, const uint8_t *, uint32_t),
                          void *opaque);
/* Caller must stop CPUs/device callbacks before destruction. */
void hv_fwcfg_destroy(HvFwCfg *f);

#endif
