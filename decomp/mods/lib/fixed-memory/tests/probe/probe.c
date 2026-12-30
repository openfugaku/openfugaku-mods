#include "fm_fixed_memory.h"
#include "x70mod.h"

static unsigned int pattern(unsigned int index)
{
    return 0xa5a50000u ^ index;
}

static unsigned int *arenaWords(void)
{
    return (unsigned int *)(FM_fixedArena()->physical | 0x40000000u);
}

__attribute__((section(".text.x70mod_runtime")))
void FM_Test_fillArena(void)
{
    unsigned int *arena = arenaWords();
    unsigned int index, words = FM_fixedArena()->bytes / 4;
    for (index = 0; index < words; index++) arena[index] = pattern(index);
}

/* 0 while every word still holds the fill; otherwise the first changed byte. */
__attribute__((section(".text.x70mod_runtime")))
unsigned int FM_Test_checkArena(void)
{
    unsigned int *arena = arenaWords();
    unsigned int index, words = FM_fixedArena()->bytes / 4;
    for (index = 0; index < words; index++)
        if (arena[index] != pattern(index)) return index * 4 + 1;
    return 0;
}

__attribute__((section(".text.x70mod_runtime")))
unsigned int FM_Test_arenaFaults(void)
{
    return FM_fixedArena()->faults;
}
