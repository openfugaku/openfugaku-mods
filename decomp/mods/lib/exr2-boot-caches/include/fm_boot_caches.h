/* Caches for EXR II boot programs that run before the stock loader enables
 * them (stage 2 and stage 3 of SD boot v2).
 *
 * fm_boot_caches_enable saves the control register and every MPU region,
 * turns the MPU off, programs the stock loader's five MPU regions (0x19e4 on
 * the X70 1.10 bootloader) with every cacheable region made write-through,
 * disables the core's other regions and turns on the MPU and both caches.
 * The X70 boot ROM hands over with its own uncached MPU map enabled
 * (SCTLR 0x00e50879, read on the camera after an SD boot v2 boot). Write-through leaves no dirty line: memory always holds every
 * store, so a device reading memory sees it after a DSB, and leaving the
 * caches needs no clean. A DMA destination is still invalidated after the
 * transfer (lib/sd-host/exr2 does this for its SDMA reads).
 *
 * fm_boot_caches_restore turns the MPU and caches off, invalidates both
 * caches, restores every region register and then the saved control value,
 * so the next program starts from the state it handed over. Code written
 * while the caches were on is visible to instruction fetch afterwards.
 * Enable does nothing when the data cache was already on: the caller then
 * runs on that map, and its dirty lines must not be invalidated. Restore
 * acts only after an enable that turned the caches on, once, so a zeroed
 * structure or a second restore leaves the state alone. */
#ifndef FM_BOOT_CACHES_H
#define FM_BOOT_CACHES_H

#include <stdint.h>

#define FM_BOOT_CACHES_MAX_REGIONS 16u

struct fm_boot_caches {
    uint32_t enabled;
    uint32_t control;
    uint32_t region_number;
    uint32_t regions;
    uint32_t base[FM_BOOT_CACHES_MAX_REGIONS];
    uint32_t size[FM_BOOT_CACHES_MAX_REGIONS];
    uint32_t access[FM_BOOT_CACHES_MAX_REGIONS];
};

void fm_boot_caches_enable(struct fm_boot_caches *saved);
void fm_boot_caches_restore(struct fm_boot_caches *saved);

#endif
