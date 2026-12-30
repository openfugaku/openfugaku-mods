/* See stock_idle.h. No stock calls: host-tested (tests/stock_idle_check.c). */
#include "stock_idle.h"

unsigned int FM_CardioXp5_filesOpen(const volatile unsigned char *table)
{
    unsigned int i, open = 0;
    for (i = 0; i < FM_CARDIO_XP5_STOCK_FILE_ENTRIES; i++) {
        const volatile unsigned char *word = table + FM_CARDIO_XP5_STOCK_FILE_FIRST + i * FM_CARDIO_XP5_STOCK_FILE_ENTRY_BYTES;
        if (word[0] | word[1] | word[2] | word[3])
            open++;
    }
    return open;
}

int FM_CardioXp5_waitIdle(unsigned int (*open_files)(void *context), void (*pause)(void *context),
                               void *context, unsigned int quiet, unsigned int limit)
{
    unsigned int looks, run = 0;
    for (looks = 0; looks < limit; looks++) {
        if (looks)
            pause(context);
        if (open_files(context))
            run = 0;
        else if (++run >= quiet)
            return 1;
    }
    return 0;
}

void FM_CardioXp5_holdSeries(struct FM_CardioXp5Hold *hold, int on, unsigned int now)
{
    if (on) {
        if (!hold->series) hold->raised = now;
        hold->series = 1;
        hold->settling = 0;
    } else if (hold->series) {
        hold->series = 0;
        hold->settling = 1;
        hold->released = hold->quiet_since = now;
    }
}

int FM_CardioXp5_seriesHolds(struct FM_CardioXp5Hold *hold, unsigned int now, unsigned int open)
{
    if (hold->series && now - hold->raised >= FM_CARDIO_XP5_HOLD_GIVEN_UP_MS)
        FM_CardioXp5_holdSeries(hold, 0, now);
    if (hold->series) return 1;
    if (!hold->settling) return 0;
    if (open) hold->quiet_since = now;
    if (now - hold->quiet_since < FM_CARDIO_XP5_HOLD_SETTLE_MS &&
        now - hold->released < FM_CARDIO_XP5_HOLD_LIMIT_MS)
        return 1;
    hold->settling = 0;
    return 0;
}

int FM_CardioXp5_holds(struct FM_CardioXp5Hold *hold, unsigned int now, unsigned int open)
{
    if (FM_CardioXp5_seriesHolds(hold, now, open)) {
        hold->open = 0;         /* a file still open after the series counts from there */
        return 1;
    }
    if (!open) {
        hold->open = 0;
        return 0;
    }
    if (!hold->open) {
        hold->open = 1;
        hold->open_since = now;
    }
    return now - hold->open_since < FM_CARDIO_XP5_HOLD_LIMIT_MS;
}

int FM_CardioXp5_holdWatched(const struct FM_CardioXp5Hold *hold)
{
    return hold->series || hold->settling || hold->open;
}
