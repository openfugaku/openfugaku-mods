#include "../../include/xp5/fm_translation.h"

/* AT leaves its answer in PAR_EL1, one register for the whole core: a task
 * switched in between the two could leave its own there. */
uint64_t FM_MemoryMapXp5_translate(uint64_t address, int write)
{
    uint64_t masked, saved, result;
    __asm__ volatile("mrs %0, daif\n\tmsr daifset, #3\n\tmrs %1, par_el1" : "=&r"(masked), "=&r"(saved) : : "memory");
    if (write)
        __asm__ volatile("at s1e1w, %0\n\tisb" : : "r"(address) : "memory");
    else
        __asm__ volatile("at s1e1r, %0\n\tisb" : : "r"(address) : "memory");
    __asm__ volatile("mrs %0, par_el1\n\tmsr par_el1, %1\n\tisb\n\tmsr daif, %2"
                     : "=&r"(result) : "r"(saved), "r"(masked) : "memory");
    return result;
}
