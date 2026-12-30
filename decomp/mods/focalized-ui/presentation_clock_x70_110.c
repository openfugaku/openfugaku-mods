#include "fm_focal_host.h"
#include "x70_timer_clock.h"
#include "x70mod.h"

/* The output boundary's timestamp and measured period, in 3 MHz timer counts.
 * Touch motion samples its finger at the frame's presentation time. */
static X70_SHARED unsigned int boundary_timestamp, boundary_interval;

#define PRESENTATION_PERIOD_COUNTS 55000u /* 18.33 ms at 3000 counts per ms */

static void boundary(void)
{
    struct timer_clock_sample sample;
    unsigned int now = x70_timer_clock_read(&sample) ? 0 : sample.timestamp;
    boundary_interval = boundary_timestamp ? now - boundary_timestamp : 0;
    boundary_timestamp = now;
}

static unsigned int counts(unsigned int periods_ahead)
{
    unsigned int last = boundary_timestamp, period = boundary_interval;
    if (!last) return 0;
    return last + (period ? period : PRESENTATION_PERIOD_COUNTS) * (periods_ahead + 1u);
}

const struct FM_FocalClock Focalized_presentationClock = {boundary, counts};
