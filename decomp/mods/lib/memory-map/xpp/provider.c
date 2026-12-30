/* The live mapping of a Cortex-A7 (X-Processor Pro and X-Processor 4): the
 * short-descriptor tables TTBR0, TTBR1 and TTBCR name, with memory types
 * through PRRR and NMRR when SCTLR.TRE is set.
 *
 * The registers hold physical table addresses. A table word is read only
 * where the processor's own translation (ATS1CPR) maps that address to
 * itself and permits a privileged read; anywhere else the tables are
 * unreadable and describe refuses, so the walk never faults. */
#include <stdint.h>

#include "fm_short_descriptor.h"
#include "../include/target/fm_memory_map_provider.h"

static void readRegisters(struct FM_ShortDescriptorRegisters *out)
{
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(out->sctlr));
    __asm__ volatile("mrc p15, 0, %0, c2, c0, 2" : "=r"(out->ttbcr));
    __asm__ volatile("mrc p15, 0, %0, c2, c0, 0" : "=r"(out->ttbr0));
    __asm__ volatile("mrc p15, 0, %0, c2, c0, 1" : "=r"(out->ttbr1));
    __asm__ volatile("mrc p15, 0, %0, c3, c0, 0" : "=r"(out->dacr));
    __asm__ volatile("mrc p15, 0, %0, c10, c2, 0" : "=r"(out->prrr));
    __asm__ volatile("mrc p15, 0, %0, c10, c2, 1" : "=r"(out->nmrr));
}

/* Whether a privileged read of physical's page, as a virtual address, maps
 * to that same page. Interrupts stay off between the translation and the PAR
 * read, and PAR is put back. */
static int identity(uint32_t physical)
{
    uint32_t state, saved, par;
    __asm__ volatile("mrs %0, cpsr\n\tcpsid if" : "=r"(state) :: "memory");
    __asm__ volatile("mrc p15, 0, %0, c7, c4, 0" : "=r"(saved));
    __asm__ volatile("mcr p15, 0, %0, c7, c8, 0\n\tisb" :: "r"(physical) : "memory");
    __asm__ volatile("mrc p15, 0, %0, c7, c4, 0" : "=r"(par));
    __asm__ volatile("mcr p15, 0, %0, c7, c4, 0\n\tisb" :: "r"(saved) : "memory");
    __asm__ volatile("msr cpsr_c, %0" :: "r"(state) : "memory");
    if (par & 1u) return 0;
    /* A supersection reports PA[31:24], with PA[39:32] in bits 23:16. */
    if (par & 2u) return (par & 0xffff0000u) == (physical & 0xff000000u);
    return (par & 0xfffff000u) == (physical & 0xfffff000u);
}

static int readWord(void *context, uint32_t physical, uint32_t *word)
{
    (void)context;
    if ((physical & 3u) || !identity(physical)) return 0;
    *word = *(const volatile uint32_t *)(uintptr_t)physical;
    return 1;
}

int FM_MemoryMap_providerGranule(const void *address, struct FM_MemoryMapRun *out)
{
    struct FM_ShortDescriptorRegisters registers;
    struct FM_ShortDescriptorGranule granule;
    readRegisters(&registers);
    if (!FM_ShortDescriptor_granule(&registers, (uint32_t)(uintptr_t)address, readWord, 0, &granule)) return 0;
    *out = (struct FM_MemoryMapRun){
        .physical = granule.physical,
        .bytes = granule.bytes,
        .mapped = granule.mapped,
        .normal = granule.normal,
        .inner_cached = granule.inner_cached,
        .outer_cached = granule.outer_cached,
        .readable = granule.readable,
        .writable = granule.writable,
    };
    return 1;
}

int FM_MemoryMap_providerAvailable(void)
{
    uint32_t ttbcr;
    __asm__ volatile("mrc p15, 0, %0, c2, c0, 2" : "=r"(ttbcr));
    return !(ttbcr & (1u << 31));
}
