/* Which notice a state machine step owes. Pure; host tested. */
#pragma once
#include <stdbool.h>

/* Recorder states: 0 idle, 1 and 2 preparing, 3 recording, 4 and 5 stopping. */
enum { FM_MovieRecordXp5_NONE, FM_MovieRecordXp5_STARTED, FM_MovieRecordXp5_ENDED };

/* state: the state byte after a step. *announced: a start has been sent and its
 * end is still owed; updated here. */
static inline int FM_MovieRecordXp5_step(unsigned int state, bool *announced)
{
    if (!*announced && state == 3) {
        *announced = true;
        return FM_MovieRecordXp5_STARTED;
    }
    if (*announced && state < 3) {
        *announced = false;
        return FM_MovieRecordXp5_ENDED;
    }
    return FM_MovieRecordXp5_NONE;
}
