#ifndef HENGEVM_WINVIRT_H
#define HENGEVM_WINVIRT_H
#include <stdint.h>
#include "cfi_flash.h"
#include "fwcfg.h"
#include "ramfb.h"
#include "gicv3.h"
#include "pcie.h"
#include "pl011.h"
#include "pl031.h"
#include "xhci.h"
#include "disk.h"

#define WINVIRT_FLASH          0x00000000ull
#define WINVIRT_FLASH_SIZE     0x04000000ull
#define WINVIRT_NVFLASH        0x04000000ull
#define WINVIRT_NVFLASH_SIZE   0x04000000ull
#define WINVIRT_GIC_DIST       0x08000000ull
#define WINVIRT_GIC_REDIST     0x080a0000ull
#define WINVIRT_UART           0x09000000ull
#define WINVIRT_RTC            0x09010000ull
#define WINVIRT_FWCFG          0x09020000ull
#define WINVIRT_PCIE_MMIO      0x10000000ull
#define WINVIRT_PCIE_MMIO_SIZE 0x2eff0000ull
#define WINVIRT_PCIE_ECAM      0x3f000000ull
#define WINVIRT_PCIE_ECAM_SIZE 0x01000000ull
#define WINVIRT_MEM            0x40000000ull
#define WINVIRT_IRQ_UART 1
#define WINVIRT_IRQ_RTC  2
#define WINVIRT_IRQ_PCIE 3

struct HvWinNvme;
typedef struct HvWinvirt {
    HvMachine *m;
    HvCpu *cpu;
    int ncpus;
    HvGic *gic;
    HvPl011 *uart;
    HvPl031 *rtc;
    HvPcie *pcie;
    HvFwCfg *fwcfg;
    HvCfiFlash *nvflash;
    HvRamfb *ramfb;
    HvXhci *usb;
    HvDisk disk, system_disk;
    struct HvWinNvme *boot_nvme, *system_nvme;
    uint8_t *flash, *ram;
    uint64_t ram_size;
} HvWinvirt;

/* ISO: read-only 2048-byte namespace and a separate 64 GiB sparse,
 * writable windows-system.raw in the same directory. Raw: boot that disk
 * writable, without attaching an ISO or creating another system disk.
 * These devices are experimental until tested with EDK2 and Windows ARM64. */
int hv_winvirt_create(HvWinvirt *,HvMachine *,HvCpu *,int,uint64_t,const char *);
int hv_winvirt_load_firmware(HvWinvirt *,const char *);
int hv_winvirt_install_dtb(HvWinvirt *);
int hv_winvirt_install_acpi(HvWinvirt *);
void hv_winvirt_reset_cpu(HvWinvirt *);
void hv_winvirt_destroy(HvWinvirt *);
/* Lifecycle-safe access to the Windows board's USB boot keyboard. */
void hv_winvirt_send_key(uint8_t usage,int down);
void hv_winvirt_send_key_linux(uint16_t code,int down);
#endif
