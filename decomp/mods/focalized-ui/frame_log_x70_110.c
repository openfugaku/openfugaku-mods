/* X70 1.10: log Focal frame stages slow enough to miss an 18.3 ms LCD
 * refresh, so the camera's event log (and every bug report) shows where
 * scrolling hitches. Release builds only; debug builds carry the full frame
 * telemetry instead. */
#include "fm_focal_host_frame.h"
#include "focal_ui.h"
#include "fm_log.h"
#include "x70_timer_clock.h"
#include "frame_log.h"

enum { SLOW_STAGE_US = 12000, SLOW_GAP_US = 40000, IDLE_GAP_US = 1000000 };
enum { STAGE_LAYOUT = 1, STAGE_BUILD, STAGE_DRAW, STAGE_GAP };

/* The timer clock's timestamp: 3 MHz counts (X70_TIMER_CLOCK_HZ) from a 1 ms
 * kernel tick and the in-period count. 0 when the clock cannot be read. */
static unsigned int now_counts(void)
{
    struct timer_clock_sample clock;
    return x70_timer_clock_read(&clock) ? 0 : clock.timestamp;
}

static unsigned int elapsed_us(unsigned int start, unsigned int end)
{
    return start && end ? (end - start) / (X70_TIMER_CLOCK_HZ / 1000000u) : 0;
}

static unsigned int layout_start, build_start, draw_start, last_presented;
/* Focal_frameWork when the layout or draw being timed began, and held frames
 * at the last presentation. */
static struct Focal_FrameWork work_start;
static unsigned int held_presented;

static void slow(unsigned int stage, unsigned int start, unsigned int limit, unsigned int cells)
{
    unsigned int elapsed = elapsed_us(start, now_counts());
    if (elapsed > limit)
        FM_Log_write(Focalized_Slow_Frame, stage, elapsed, cells,
                      Focal_frameWork.layer_passes - work_start.layer_passes,
                      Focal_frameWork.table_slots - work_start.table_slots);
}

static void prepare(void)
{
    layout_start = now_counts();
    work_start = Focal_frameWork;
}
static void layout_end(int retained, unsigned int cells, unsigned int window_rows)
{
    (void)retained; (void)window_rows;
    if (elapsed_us(layout_start, now_counts()) > SLOW_STAGE_US)
        FM_LOG_TEXT("FUI layout cause", FM_FocalHost_layoutCause);
    slow(STAGE_LAYOUT, layout_start, SLOW_STAGE_US, cells);
}
static void draw_begin(void)
{
    draw_start = now_counts();
    work_start = Focal_frameWork;
}
static void draw_end(void) { slow(STAGE_DRAW, draw_start, SLOW_STAGE_US, 0); }
static void build_begin(void) { build_start = now_counts(); }
static void build_end(void) { slow(STAGE_BUILD, build_start, SLOW_STAGE_US, 0); }
static void presented(void)
{
    unsigned int now = now_counts(), gap = elapsed_us(last_presented, now);
    if (FM_FocalHost_animationStepping && gap > SLOW_GAP_US && gap < IDLE_GAP_US)
        FM_Log_write(Focalized_Slow_Frame, STAGE_GAP, gap, 0,
                      Focal_frameWork.held_frames - held_presented, 0);
    held_presented = Focal_frameWork.held_frames;
    last_presented = now;
}

const struct FM_FocalObserver Focalized_frameLog = {
    .prepare = prepare,
    .layout_end = layout_end,
    .draw_begin = draw_begin,
    .draw_end = draw_end,
    .build_start = build_begin,
    .build_end = build_end,
    .presented = presented,
};
