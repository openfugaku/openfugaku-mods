#ifndef FM_BOOT_PATCH_CACHE_H
#define FM_BOOT_PATCH_CACHE_H

/* Cleans D-cache and invalidates I-cache over the touched lines.
 * The build selects the processor's implementation and line size. */
void fm_boot_patch_cache_maintain(unsigned int start, unsigned int length);

#endif
