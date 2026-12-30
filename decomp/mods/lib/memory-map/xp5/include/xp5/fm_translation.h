#ifndef FM_MEMORY_MAP_XP5_TRANSLATION_H
#define FM_MEMORY_MAP_XP5_TRANSLATION_H

#include <stdint.h>

/* What the MMU answers for one privileged access to address, a load or a
 * store: PAR_EL1 after AT S1E1R or AT S1E1W. Nothing is accessed.
 * Interrupts are masked from the question to the answer and PAR_EL1 is put
 * back, so neither another task's translation nor this one ends up in the
 * other's hands (arch/aarch64/translate.c). */
uint64_t FM_MemoryMapXp5_translate(uint64_t address, int write);

#endif
