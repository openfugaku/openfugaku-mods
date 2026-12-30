#ifndef FM_SHORT_DESCRIPTOR_H
#define FM_SHORT_DESCRIPTOR_H

/* The ARMv7-A short-descriptor translation table format (VMSAv7): which
 * granule of the mapping holds an address, where it goes and as what. The
 * format's virtual and table addresses are 32 bits wide; output addresses
 * reach 40 bits through supersections. */

#include <stdint.h>

/* The registers a walk depends on, as the processor holds them. */
struct FM_ShortDescriptorRegisters {
    uint32_t sctlr;             /* M (bit 0), TRE (28), AFE (29) */
    uint32_t ttbcr;             /* N (2:0), PD0 (4), PD1 (5), EAE (31) */
    uint32_t ttbr0;
    uint32_t ttbr1;
    uint32_t dacr;
    uint32_t prrr;              /* read when SCTLR.TRE is set */
    uint32_t nmrr;
};

/* Reads the table word at a physical address into *word. 1 when read, 0
 * when that word cannot be read. */
typedef int (*FM_ShortDescriptorRead)(void *context, uint32_t physical, uint32_t *word);

struct FM_ShortDescriptorGranule {
    uint64_t physical;          /* where the address asked about goes; 0 when unmapped */
    uint32_t bytes;             /* from that address to the end of its granule, at least 1 */
    uint8_t mapped;             /* a translation exists */
    uint8_t normal;             /* Normal memory, not Device or Strongly-ordered */
    uint8_t inner_cached;       /* the inner policy is not Non-cacheable */
    uint8_t outer_cached;
    uint8_t readable;           /* a privileged read is permitted */
    uint8_t writable;           /* a privileged write is permitted */
};

/* Fills *out with the granule of the mapping that holds va: a 1 MiB section
 * or fault, a 16 MiB supersection, a 64 KiB or 4 KiB page, or a 4 KiB fault
 * in a second-level table. 1 when filled; 0 when a table word cannot be read
 * or the registers select something this format does not describe: the
 * long-descriptor format (TTBCR.EAE) or a table whose walks are disabled
 * (TTBCR.PD0, PD1). With the MMU off (SCTLR.M clear) every address maps to
 * itself as Strongly-ordered memory. */
int FM_ShortDescriptor_granule(const struct FM_ShortDescriptorRegisters *registers, uint32_t va,
                               FM_ShortDescriptorRead read, void *context,
                               struct FM_ShortDescriptorGranule *out);

#endif
