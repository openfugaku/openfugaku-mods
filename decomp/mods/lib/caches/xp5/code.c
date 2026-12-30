#include "../include/fm_code_cache.h"

__attribute__((noinline)) void FM_Caches_syncCode(unsigned long start, unsigned long bytes)
{
    unsigned long ctr;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(ctr));
    const unsigned long data_line = 4ul << ((ctr >> 16) & 15);
    const unsigned long instruction_line = 4ul << (ctr & 15);
    for (unsigned long line = start & ~(data_line - 1); line < start + bytes; line += data_line)
        __asm__ volatile("dc cvac, %0" : : "r"(line) : "memory");
    /* Publish to PoC, including data consumed on another core. These callers
     * cannot assume an inner-shareable mapping or a shared point of unification. */
    __asm__ volatile("dsb sy" : : : "memory");
    for (unsigned long line = start & ~(instruction_line - 1); line < start + bytes; line += instruction_line)
        __asm__ volatile("ic ivau, %0" : : "r"(line) : "memory");
    __asm__ volatile("dsb sy\n\tisb" : : : "memory");
}

__attribute__((noinline)) void FM_Caches_acquireCode(void)
{
    /* Run in resident code after acquiring the publication, before entering
     * the image. Cover the receiver's inner domain, including migration within
     * it. The producer's ISB cannot synchronize this core's pipeline. */
    __asm__ volatile("ic ialluis\n\tdsb sy\n\tisb" : : : "memory");
}
