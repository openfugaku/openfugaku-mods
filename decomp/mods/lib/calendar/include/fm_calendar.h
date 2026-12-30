/* The camera's date and time. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

struct FM_CalendarTime {
    uint16_t year; /* 2026 */
    uint8_t month, day, hour, minute, second; /* month and day from 1 */
};

/* The local time stock shows and stamps files with (AREA SETTING and DST applied), from stock's copy of the clock:
 * it does not wait and any task may call it. False when stock has no time to give. The fields are stock's as they
 * are: a camera whose clock was never set gives whatever stock shows. */
bool FM_Calendar_read(struct FM_CalendarTime *time);

/* Whether the date and time have been set on the camera. Until then stock counts from a date of its own. */
bool FM_Calendar_isSet(void);
