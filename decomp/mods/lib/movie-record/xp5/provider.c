/* X-Processor 5 movie recording notices (NOTES.md). */
#include <stdbool.h>
#include <stdint.h>

#include "api.h"
#include "fm_event.h"
#include "fm_hook.h"
#include "movie_record_xp5_target.generated.h"
#include "../include/fm_movie_record.h"
#include "fm_movie_record_xp5_rules.h"

FM_NOTICE_EVENT_DEFINE(FM_MovieRecordStarted);
FM_NOTICE_EVENT_DEFINE(FM_MovieRecordEnded);

/* Only the recorder task runs the state machine, so no lock is needed. */
static bool announced;

static int step(int kind, const void *message)
{
    int result = FM_STOCK(xm5_movie_rec_sm)(kind, message);
    switch (FM_MovieRecordXp5_step(*(const volatile uint8_t *)MOVIE_RECORD_XP5_MOVIE_RECORD_STATE,
                                   &announced)) {
    case FM_MovieRecordXp5_STARTED:
        FM_MovieRecordStarted_emit();
        break;
    case FM_MovieRecordXp5_ENDED:
        FM_MovieRecordEnded_emit();
        break;
    }
    return result;
}

FM_HOOK_ENTRY(xm5_movie_rec_sm, step);
