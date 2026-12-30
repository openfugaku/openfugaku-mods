/* The only hardware access of the flash-loader C code. */
#ifndef FFL_HW_H
#define FFL_HW_H
#include "ffl_format.h"

#ifdef __GNUC__
#define FFL_NORETURN __attribute__((noreturn))
#else
#define FFL_NORETURN
#endif

u32 ffl_hw_read32(u32 address);
void ffl_hw_write32(u32 address, u32 value);
void ffl_hw_copy_words(u32 destination, u32 source, u32 bytes); /* multiple of 32, no overlap */
void ffl_hw_zero_words(u32 destination, u32 bytes);             /* multiple of 32 */
/* Nonzero when a store to this address succeeds now: a privileged-write translation of it finds a mapping. */
int ffl_hw_can_write(u32 address);
/* A word of a VA == PA region whose translation is invalid but still holds its own address (the X-T4's lazily
 * mapped overlay arena): map that section or small page RW Normal for this one store, then restore the invalid
 * entry. 1 applied, 2 already the replacement, -1 another word, 0 not such a mapping (nothing written). */
int ffl_hw_write_unmapped(u32 address, u32 expected, u32 replacement);
void ffl_hw_barrier(void);
void ffl_hw_clean_word(u32 address);
void ffl_hw_code_sync(void);
void ffl_hw_icache(int on);
u32 ffl_hw_core_id(void);
u32 ffl_hw_sctlr(void);
u32 ffl_hw_cpsr(void);
void ffl_hw_cycles_enable(void);
u32 ffl_hw_cycles(void);
void ffl_hw_spin_hint(void);
FFL_NORETURN void ffl_hw_enter_ram0(void);
FFL_NORETURN void ffl_hw_halt(void);

#endif
