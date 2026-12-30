/* The release frame log times stages on the X70 timer clock: a kernel tick in
 * 1 ms units that steps 10 per 10 ms interrupt, and a 3 MHz count running down
 * from 30000 within the period. A stage that crosses a tick is logged at its
 * real length, and one under 12 ms is not logged. */
#include "fm_focal_host_frame.h"
#include "focal_ui.h"
#include "fm_log.h"
#include "x70_timer_clock.h"
#include "frame_log.h"
#include <assert.h>
#include <stdio.h>

struct Focal_FrameWork Focal_frameWork;
volatile unsigned int FM_FocalHost_animationStepping;
volatile unsigned int FM_FocalHost_layoutCause;
struct timer_clock_state x70_timer_clock_state;

/* Timer counts since boot; each raw read advances it by 1 us. */
static unsigned int counts;
static unsigned int writes, texts, logged_stage, logged_us;

static int raw_read(struct timer_clock_raw *raw)
{
    counts += 3;
    raw->tick = counts / 30000u * 10u;
    raw->reload = 30000u;
    raw->count = 30000u - counts % 30000u;
    raw->control = 0x23u;
    return 0;
}

int x70_timer_clock_read(struct timer_clock_sample *out)
{
    return timer_clock_read(&x70_timer_clock_state, raw_read, X70_TIMER_CLOCK_COUNTS_PER_TICK, out);
}

unsigned int FM_Log_write(unsigned int event, unsigned int subject, unsigned int argument0,
                          unsigned int argument1, unsigned int callback, unsigned int invocation)
{
    (void)event; (void)argument1; (void)callback; (void)invocation;
    ++writes;
    logged_stage = subject;
    logged_us = argument0;
    return 1;
}

void FM_Log_text(const char *utf8, unsigned int value)
{
    (void)utf8; (void)value;
    ++texts;
}

/* One layout of `us` microseconds starting `offset_us` into a 10 ms period. */
static void layout(unsigned int offset_us, unsigned int us)
{
    counts = (counts / 30000u + 1u) * 30000u + offset_us * 3u;
    Focalized_frameLog.prepare();
    counts += us * 3u;
    Focalized_frameLog.layout_end(0, 0, 0);
}

int main(void)
{
    layout(9000, 15000);
    assert(writes == 1 && texts == 1 && logged_stage == 1);
    assert(logged_us >= 15000 && logged_us < 15100);

    layout(9000, 8000);
    assert(writes == 1 && texts == 1);

    layout(100, 34000);
    assert(writes == 2 && texts == 2 && logged_us >= 34000 && logged_us < 34100);
    puts("frame log clock: OK");
    return 0;
}
