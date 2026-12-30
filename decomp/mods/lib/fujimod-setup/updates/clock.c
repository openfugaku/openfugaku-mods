/* The clock behind CHECK FOR UPDATES' "Built 3 weeks ago · Checked 2 days
 * ago": the camera calendar, the build's age and the last check. */
#include "../setup_internal.h"
#include "fm_setup_update_platform.h"
#include "fm_nuttx_net_platform.h"

#include <string.h>
#include <time.h>

static int date_epoch(const char *date, uint32_t *epoch)
{
    unsigned int year = 0, month = 0, day = 0;
    unsigned int index;
    int adjusted_year, era, year_of_era, day_of_year, day_of_era;
    static const unsigned char month_days[] = {31, 28, 31, 30, 31, 30,
                                                31, 31, 30, 31, 30, 31};
    unsigned int maximum_day;
    int64_t days;

    if (!date || strlen(date) != 10 || date[4] != '-' || date[7] != '-')
        return 0;
    for (index = 0; index < 10; ++index) {
        if (index == 4 || index == 7)
            continue;
        if (date[index] < '0' || date[index] > '9')
            return 0;
    }
    for (index = 0; index < 4; ++index)
        year = year * 10u + (unsigned int)(date[index] - '0');
    month = (unsigned int)(date[5] - '0') * 10u +
            (unsigned int)(date[6] - '0');
    day = (unsigned int)(date[8] - '0') * 10u +
          (unsigned int)(date[9] - '0');
    if (month < 1 || month > 12 || day < 1)
        return 0;
    maximum_day = month_days[month - 1];
    if (month == 2 && (year % 4u == 0u) &&
        (year % 100u != 0u || year % 400u == 0u))
        maximum_day = 29;
    if (day > maximum_day)
        return 0;

    adjusted_year = (int)year - (month <= 2u);
    era = (adjusted_year >= 0 ? adjusted_year : adjusted_year - 399) / 400;
    year_of_era = adjusted_year - era * 400;
    day_of_year = (153 * ((int)month + (month > 2u ? -3 : 9)) + 2) / 5 +
                  (int)day - 1;
    day_of_era = year_of_era * 365 + year_of_era / 4 - year_of_era / 100 +
                 day_of_year;
    days = (int64_t)era * 146097 + day_of_era - 719468;
    if (days < 0 || days > (int64_t)UINT32_MAX / 86400)
        return 0;
    *epoch = (uint32_t)(days * 86400);
    return 1;
}

static uint32_t build_age(uint32_t now, const char *date)
{
    uint32_t epoch;
    if (!date_epoch(date, &epoch) || now < epoch)
        return 0;
    return (now - epoch) / 86400u;
}

/* The clock and the fields read from it.  The page reads the state on the
 * UI task, which must not wait on the camera calendar, so this is the clock
 * a worker last read (read_calendar, when the extension loads), carried by
 * stock ticks. */
void FM_SetupUpdates__refresh_clock(struct FM_SetupState *state)
{
    struct timespec now;
    uint64_t checked = FM_Setup__update_last_checked();
    state->now = fm_nuttx_net_clock_cached(&now) == 0 && now.tv_sec > 0 &&
                 (uint64_t)now.tv_sec <= UINT32_MAX ? (uint32_t)now.tv_sec : 0;
    state->build_days = build_age(state->now, state->build.date);
    state->last_checked = checked <= UINT32_MAX ? (uint32_t)checked : 0;
}

/* The camera calendar is read on the extension loader's work task, never on
 * the UI task, and before the first job is dispatched to the net worker. */
void FM_SetupUpdates__read_calendar(void)
{
    (void)time(0);
    FM_Setup__changed();
}
