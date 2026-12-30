/* X-Processor 5 movie noise reduction. Both sites are in the middle of a stock
 * function (NOTES.md); the thunks in arch/aarch64/hooks.S call here. */
#include <stdint.h>

#include "fm_event.h"
#include "fm_hook.h"
#include "movie_nr_xp5_target.generated.h"
#include "../include/fm_movie_nr.h"
#include "fm_movie_nr_xp5_rules.h"

extern void FM_MovieNrXp5_preset(void);
extern void FM_MovieNrXp5_temporal(void);

/* Where each thunk resumes stock. */
const unsigned long FM_MovieNrXp5_presetResume = MOVIE_NR_XP5_MOVIE_NR_PRESET_SITE + 4;
const unsigned long FM_MovieNrXp5_temporalResume = MOVIE_NR_XP5_MOVIE_NR_TNR_SITE + 4;
const unsigned long FM_MovieNrXp5_temporalSkip = MOVIE_NR_XP5_MOVIE_NR_TNR_OFF;

FM_HOOK_INSN(MOVIE_NR_XP5_MOVIE_NR_PRESET_SITE, FM_MovieNrXp5_preset, MOVIE_NR_XP5_MOVIE_NR_PRESET_WORD);
FM_HOOK_INSN(MOVIE_NR_XP5_MOVIE_NR_TNR_SITE, FM_MovieNrXp5_temporal, MOVIE_NR_XP5_MOVIE_NR_TNR_WORD);

/* The stock menu's text ids for the lowest level name firmware text "OFF".
 * To become declared choice text once lib/menu-tree covers this body. */
FM_HOOK_WORD(MOVIE_NR_XP5_MOVIE_NR_LABEL_1, MOVIE_NR_XP5_MOVIE_NR_OFF_TEXT,
             MOVIE_NR_XP5_MOVIE_NR_LABEL_1_WORD, FM_PHASE_STARTUP);
FM_HOOK_WORD(MOVIE_NR_XP5_MOVIE_NR_LABEL_2, MOVIE_NR_XP5_MOVIE_NR_OFF_TEXT,
             MOVIE_NR_XP5_MOVIE_NR_LABEL_2_WORD, FM_PHASE_STARTUP);
FM_HOOK_WORD(MOVIE_NR_XP5_MOVIE_NR_LABEL_3, MOVIE_NR_XP5_MOVIE_NR_OFF_TEXT,
             MOVIE_NR_XP5_MOVIE_NR_LABEL_3_WORD, FM_PHASE_STARTUP);

FM_EVENT_DEFINE(FM_MovieNrLevel);

static bool off(unsigned int level)
{
    bool off = false;
    FM_MovieNrLevel_emit(&(struct FM_MovieNrLevel){level == 0, &off});
    return off;
}

/* context: the IQ context xm5_nr_subblock0 received; caller: its return
 * address. The result replaces the preset selector; 1 is the neutral preset. */
unsigned int FM_MovieNrXp5_presetValue(const uint8_t *context, uintptr_t caller)
{
    const uint32_t *words = (const uint32_t *)context;
    if (FM_MovieNrXp5_changes(words[0xf4 / 4], caller == MOVIE_NR_XP5_MOVIE_NR_PRESET_CALLER)
        && off(words[0x1a0 / 4]))
        return 1;
    return words[0x248 / 4];
}

unsigned int FM_MovieNrXp5_temporalOff(void)
{
    const volatile uint32_t *level = (const volatile uint32_t *)MOVIE_NR_XP5_MOVIE_NR_LEVEL;
    return off(*level);
}
