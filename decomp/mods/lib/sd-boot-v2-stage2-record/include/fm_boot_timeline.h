/* Boot timeline: the running cycle total of x70_ota_cycles.h at each step of
 * EXR II stages 2 and 3, as low 32-bit words. Readable over USB after the
 * boot; the range lies above the stage-2 record, progress word and cycle
 * total, below stage 3. */
#ifndef FM_BOOT_TIMELINE_H
#define FM_BOOT_TIMELINE_H

#include "x70_ota_cycles.h"

#define FM_BOOT_TIMELINE_WORDS 24u

enum fm_boot_step {
    FM_BOOT_STEP_STAGE2 = 0,
    FM_BOOT_STEP_STAGE2_SD_READY = 1,
    FM_BOOT_STEP_STAGE2_SD_FAST = 2,
    FM_BOOT_STEP_STAGE2_MOUNTED = 3,
    FM_BOOT_STEP_STAGE2_PLANNED = 4,
    FM_BOOT_STEP_STAGE2_STAGE3_LOADED = 5,
    /* Not a time: which stage 1 started this boot (enum
     * x70_ota_stage1_source), for whoever writes the boot record. */
    FM_BOOT_WORD_STAGE1_SOURCE = 6,
    FM_BOOT_STEP_STAGE3 = 8,
    FM_BOOT_STEP_STAGE3_CACHES = 9,
    FM_BOOT_STEP_STAGE3_SD_READY = 10,
    FM_BOOT_STEP_STAGE3_MOUNTED = 11,
    FM_BOOT_STEP_STAGE3_PATCH_READ = 12,
    FM_BOOT_STEP_STAGE3_PARSED = 13,
    FM_BOOT_STEP_STAGE3_VERIFIED = 14,
    FM_BOOT_STEP_STAGE3_IMMEDIATE = 15,
    FM_BOOT_STEP_STAGE3_RESIDENT = 16,
    FM_BOOT_STEP_STAGE3_RECORDED = 17,
    FM_BOOT_STEP_STAGE3_DONE = 18,
    FM_BOOT_STEP_STAGE3_BOOT_FILES = 19,
};

/* Words 20-23: the resident apply in the stock boot, group 0 (the first
 * trigger) and group 1 start and finish, call runs included. A range trigger
 * that applies a group over several calls leaves its last call's times.
 * Only stage 3's resident part writes them. They are macros, not enum
 * constants, so stage 2, which also includes this header, compiles to the
 * same bytes: GCC numbers a translation unit's static locals by declaration
 * count, and that numbering orders stage 2's BSS. */
/* Word 7: stage 3 has recorded this boot's session in HEALTH.JSN, between
 * the mount and the patch read. A macro for the same reason. */
#define FM_BOOT_STEP_STAGE3_SESSION ((enum fm_boot_step)7)
#define FM_BOOT_STEP_RESIDENT_GROUP0 ((enum fm_boot_step)20)
#define FM_BOOT_STEP_RESIDENT_GROUP0_DONE ((enum fm_boot_step)21)
#define FM_BOOT_STEP_RESIDENT_GROUP1 ((enum fm_boot_step)22)
#define FM_BOOT_STEP_RESIDENT_GROUP1_DONE ((enum fm_boot_step)23)

static inline void fm_boot_timeline_clear(void)
{
    volatile unsigned int *words = (volatile unsigned int *)FM_BOOT_TIMELINE_BASE;
    unsigned int index;
    for (index = 0; index < FM_BOOT_TIMELINE_WORDS; ++index)
        words[index] = 0;
}

static inline void fm_boot_timeline_mark(enum fm_boot_step step)
{
    ((volatile unsigned int *)FM_BOOT_TIMELINE_BASE)[step] =
        (unsigned int)fm_boot_cycles_snapshot();
}

static inline unsigned int fm_boot_timeline_word(enum fm_boot_step step)
{
    return ((volatile unsigned int *)FM_BOOT_TIMELINE_BASE)[step];
}

static inline void fm_boot_timeline_set(enum fm_boot_step step, unsigned int value)
{
    ((volatile unsigned int *)FM_BOOT_TIMELINE_BASE)[step] = value;
}
#endif
