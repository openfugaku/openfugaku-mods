#include "fm_frame_schedule.h"

static unsigned int take(volatile unsigned int *flag)
{
    return __sync_lock_test_and_set(flag, 0);
}

static enum FM_FrameNext post(const struct FM_FrameSchedule *schedule, unsigned int now_ms)
{
    return schedule->drawn && now_ms - schedule->drawn_ms < FM_FRAME_GAP_MS ? FM_FRAME_ASK_UI : FM_FRAME_POST;
}

enum FM_FrameNext FM_FrameSchedule_request(struct FM_FrameSchedule *schedule,
                                           enum FM_FrameSource source)
{
    schedule->requested = 1;
    if (source == FM_FRAME_FROM_DRAW) schedule->follow_up = 1;
    __sync_synchronize();
    /* The boundary looks at `requested` after it clears `at_boundary`. */
    if (source != FM_FRAME_FROM_TASK || schedule->at_boundary) return FM_FRAME_REST;
    if (schedule->rendering) {
        (void)__sync_lock_test_and_set(&schedule->after_render, 1);
        __sync_synchronize();
        if (schedule->rendering) return FM_FRAME_REST;
        /* The draw may have ended between the two reads: this caller posts. */
        (void)take(&schedule->after_render);
    }
    return FM_FRAME_POST;
}

enum FM_FrameNext FM_FrameSchedule_boundary(struct FM_FrameSchedule *schedule, int work,
                                            unsigned int now_ms)
{
    schedule->at_boundary = 0;
    __sync_synchronize();
    if (!schedule->requested && !work) return FM_FRAME_REST;
    if (schedule->rendering) {
        (void)__sync_lock_test_and_set(&schedule->boundary, 1);
        __sync_synchronize();
        if (schedule->rendering) return FM_FRAME_REST;
        (void)take(&schedule->boundary);
    }
    return post(schedule, now_ms);
}

enum FM_FrameNext FM_FrameSchedule_due(const struct FM_FrameSchedule *schedule,
                                       unsigned int now_ms)
{
    return schedule->requested ? post(schedule, now_ms) : FM_FRAME_REST;
}

void FM_FrameSchedule_begin(struct FM_FrameSchedule *schedule)
{
    (void)take(&schedule->boundary);
}

enum FM_FrameNext FM_FrameSchedule_end(struct FM_FrameSchedule *schedule,
                                       enum FM_FrameOutcome outcome, int shown,
                                       int work, int unpaced, unsigned int now_ms)
{
    if (outcome != FM_FRAME_WAITED) {
        schedule->drawn_ms = now_ms;
        schedule->drawn = 1;
    }
    __sync_synchronize();
    schedule->rendering = 0;
    __sync_synchronize();
    const unsigned int asked = take(&schedule->after_render);
    const unsigned int follow_up = take(&schedule->follow_up);
    const unsigned int boundary = take(&schedule->boundary);
    if (asked) return FM_FRAME_POST;
    if (!shown) return follow_up && schedule->requested ? FM_FRAME_ASK_UI : FM_FRAME_REST;
    if (!schedule->requested && !work) return FM_FRAME_REST;
    /* A drawn frame's flip is due at the next boundary, which posts. */
    if (outcome == FM_FRAME_DREW && !unpaced) return FM_FRAME_REST;
    return boundary || outcome == FM_FRAME_DREW ? post(schedule, now_ms) : FM_FRAME_REST;
}
