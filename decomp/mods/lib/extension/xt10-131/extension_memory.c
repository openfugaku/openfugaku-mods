/* X-T10 1.31 extension memory: spare memory held only while the extension is
 * loaded. The X-T10 has no checked main-JPEG slot lease (lib/record-memory
 * needs record_group_reference_counts, which no X-T10 fact locates), so the
 * image always comes from lib/spare-memory: 0x2488000..0x2568000 or
 * 0x1ff26000..0x20000000, outside the stock Wi-Fi stack's fixed storage
 * (the TCP/IP heap 0x1d000000..0x1d322280 that station start clears, and the
 * socket arena at 0x5d880000). The
 * body has an uncached alias, so the loader reads through it: the
 * reservation is uncached and the image runs from its cached view. */
#include "x70_spare_memory.h"
#include "../include/fm_extension_memory.h"

#define UNCACHED 0x40000000u

unsigned char *FM_ExtensionMemory_reserve(unsigned int bytes, unsigned int alignment)
{
    unsigned char *base = x70_spare_memory_reserve(bytes, alignment);
    if (!base) return 0;
    return (unsigned char *)((unsigned int)base & ~UNCACHED);
}

void FM_ExtensionMemory_release(unsigned char *base)
{
    if (!base) return;
    x70_spare_memory_release((void *)((unsigned int)base | UNCACHED));
}
