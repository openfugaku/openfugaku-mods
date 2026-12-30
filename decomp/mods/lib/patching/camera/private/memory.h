#ifndef FM_BOOT_PATCH_MEMORY_H
#define FM_BOOT_PATCH_MEMORY_H

#include <stdint.h>

#ifdef FM_BOOT_PATCH_HOST
/* The host test maps 32-bit RAM addresses onto its own buffers. */
void *fm_boot_patch_host_memory(uint32_t address, uint32_t length);
static inline void *fm_boot_patch_memory(uint32_t address, uint32_t length)
{
    return fm_boot_patch_host_memory(address, length);
}
#else
/* On the camera an address is already a RAM pointer. */
static inline void *fm_boot_patch_memory(uint32_t address, uint32_t length)
{
    (void)length;
    return (void *)(uintptr_t)address;
}
#endif

#endif
