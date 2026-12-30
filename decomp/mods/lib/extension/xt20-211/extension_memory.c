/* X-T20 2.11 extension memory: its high DRAM alias is read-only, so the
 * linker reserves the extension region in the resident image and one
 * extension holds it at a time. */
#include "../include/fm_extension_memory.h"

extern unsigned char __xpp_extension_start[], __xpp_extension_end[];
static int reserved;

unsigned char *FM_ExtensionMemory_reserve(unsigned int bytes, unsigned int alignment)
{
    unsigned int base = (unsigned int)__xpp_extension_start;
    unsigned int end = (unsigned int)__xpp_extension_end;
    if (!bytes || bytes > end - base || !alignment || (alignment & (alignment - 1)) ||
        (base & (alignment - 1)) || reserved)
        return 0;
    reserved = 1;
    return __xpp_extension_start;
}

void FM_ExtensionMemory_release(unsigned char *base)
{
    if (base == __xpp_extension_start)
        reserved = 0;
}
