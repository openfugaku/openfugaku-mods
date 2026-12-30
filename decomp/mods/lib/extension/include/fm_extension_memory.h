#ifndef FM_EXTENSION_MEMORY_H
#define FM_EXTENSION_MEMORY_H

/* Where a trusted extension image lives while it is loaded: the body's
 * adapter (lib/extension/<target>) lends memory only between load and
 * unload. Task context. */

/* At least `bytes`, aligned to `alignment` (a power of two), as the cached
 * alias of executable DRAM, or 0 when the body has no room now. */
unsigned char *FM_ExtensionMemory_reserve(unsigned int bytes, unsigned int alignment);
/* Returns what FM_ExtensionMemory_reserve gave. */
void FM_ExtensionMemory_release(unsigned char *base);

#endif
