#ifndef FM_DATE_STAMP_CLOCK_H
#define FM_DATE_STAMP_CLOCK_H

#include <stdbool.h>
#include <stdint.h>
#include "../../stamp.h"

typedef struct {
    unsigned char civil[6];
    uint64_t ticks;
    uint32_t hz;
} FM_StampReference;

/* Within the supported century 2000 is a leap year and 2100 is out of range. */
static unsigned int month_days(unsigned int year, unsigned int month)
{
    static const unsigned char days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return days[month - 1] + (month == 2 && year % 4 == 0);
}

static bool FM_StampAt(const FM_StampReference *base, uint64_t ticks, struct stamp_clock *out)
{
    const unsigned char *c = base->civil;
    unsigned int y = c[0], m = c[1], d = c[2];
    if (!base->hz || ticks < base->ticks || y > 99 || !m || m > 12 ||
        !d || d > month_days(y, m) || c[3] >= 24 || c[4] >= 60 || c[5] >= 60)
        return false;

    uint64_t elapsed = (ticks - base->ticks) / base->hz;
    if (elapsed > UINT32_MAX)
        return false;
    uint64_t seconds = elapsed + c[3] * 3600 + c[4] * 60 + c[5];
    d += seconds / 86400;
    while (d > month_days(y, m)) {
        d -= month_days(y, m);
        if (++m > 12) {
            m = 1;
            if (++y > 99)
                return false;
        }
    }
    *out = (struct stamp_clock){y, m, d, seconds / 3600 % 24, seconds / 60 % 60};
    return true;
}

#endif
