#include "fm_frame_crew.h"

struct member_lane {
    struct FM_RowLane lane;
    const struct FM_FrameCrewRows *rows;
};

static int live(const struct FM_RowLane *lane)
{
    return !__atomic_load_n(&((const struct member_lane *)lane)->rows->stopped, __ATOMIC_ACQUIRE);
}

static void take_rows(void *context, uint32_t member)
{
    struct FM_FrameCrewRows *r = context;
    struct member_lane own = {{member, live}, r};
    uint32_t row;
    for (;;) {
        if (__atomic_load_n(&r->next, __ATOMIC_ACQUIRE) + r->members < r->rows)
            r->slept[member] += FM_FrameCrew_giveWay(r->threads, member);
        if (!live(&own.lane) || (row = __atomic_fetch_add(&r->next, 1, __ATOMIC_ACQ_REL)) >= r->rows)
            break;
        r->work(r->job, row, row + 1, &own.lane);
    }
}

static int run(const struct FM_RowCrew *crew, FM_RowWork work, const void *job, unsigned int bytes, unsigned int rows)
{
    struct FM_FrameCrewRows *r = (struct FM_FrameCrewRows *)crew;
    uint32_t i;
    if (!r->members || r->stopped || bytes > FM_ROW_JOB_BYTES)
        return 0;
    /* The members read their own copy: a late one never reads the caller's stack. */
    for (i = 0; i < bytes; ++i)
        ((unsigned char *)r->job)[i] = ((const unsigned char *)job)[i];
    r->work = work;
    r->rows = rows;
    __atomic_store_n(&r->next, 0, __ATOMIC_RELEASE);
    FM_FrameCrew_wake(r->threads, r->members, take_rows, r);
    if (FM_FrameCrew_wait(r->threads, r->members))
        return 1;
    __atomic_store_n(&r->stopped, 1, __ATOMIC_RELEASE);
    return 0;
}

void FM_FrameCrew_rows(struct FM_FrameCrewRows *r, struct FM_FrameCrew *threads, uint32_t members)
{
    uint32_t i;
    r->crew.run = run;
    r->threads = threads;
    r->members = members;
    r->rows = r->next = r->stopped = 0;
    for (i = 0; i < FM_FRAME_CREW_MEMBERS; ++i)
        r->slept[i] = 0;
}
