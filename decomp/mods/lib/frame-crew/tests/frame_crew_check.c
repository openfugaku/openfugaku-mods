/* The crew's rows on real threads: each row done once, the job read from the crew's own copy, a lost thread told. */
#include "fake_threads.h"
#include <stdio.h>
#include <stdlib.h>

#define ROWS 1000u
static unsigned char done[ROWS];
static uint32_t lanes_seen[FM_FRAME_CREW_MEMBERS];

struct job { unsigned char *done; uint32_t rows; char fill[48]; };

static void mark(const void *job, unsigned int first, unsigned int last, const struct FM_RowLane *lane)
{
    const struct job *j = job;
    assert(last == first + 1 && last <= j->rows && lane->index < FM_FRAME_CREW_MEMBERS);
    __atomic_fetch_add(&lanes_seen[lane->index], 1, __ATOMIC_RELAXED);
    if (FM_RowLane_live(lane))
        __atomic_fetch_add(&j->done[first], 1, __ATOMIC_RELAXED);
}

int main(void)
{
    static struct FM_FrameCrew crew;
    static struct FM_FrameCrewRows rows;
    static const char *const names[] = {"a", "b", "c", "d"};
    static _Alignas(64) unsigned char stacks[4 * 8192];
    struct FM_FrameCrewPlan plan = {stacks, 8192, 4, 1, names, 0, 0, 0};
    uint32_t k, n, refused, total;
    struct job job = {done, 0, {0}};
    assert(sizeof job == FM_ROW_JOB_BYTES);
    for (refused = 0; refused < 5; ++refused)
        for (n = 0; n < 7; ++n) {
            static const uint32_t counts[] = {0, 1, 3, 4, 5, 149, ROWS};
            uint32_t members;
            fake.members_refused = refused;
            members = FM_FrameCrew_begin(&crew, &plan);
            assert(members == 4 - refused);
            FM_FrameCrew_rows(&rows, &crew, members);
            memset(done, 0, sizeof done);
            memset(lanes_seen, 0, sizeof lanes_seen);
            job.rows = counts[n];
            assert(rows.crew.run(&rows.crew, mark, &job, sizeof job, counts[n]) == (members != 0));
            for (k = 0; k < ROWS; ++k)
                assert(done[k] == (members && k < counts[n]));
            for (total = k = 0; k < 4; ++k) {
                assert(!lanes_seen[k] || k < members);
                total += lanes_seen[k];
            }
            assert(total == (members ? counts[n] : 0) && rows.slept[1] <= lanes_seen[1] + 1u && (counts[n] > members || !rows.slept[1]) && !rows.slept[0]);
            assert(FM_FrameCrew_end(&crew) && !fake.alive);
        }
    /* A job that is too long is refused; after a lost thread nothing runs again. */
    fake.members_refused = 0;
    FM_FrameCrew_rows(&rows, &crew, FM_FrameCrew_begin(&crew, &plan));
    assert(!rows.crew.run(&rows.crew, mark, &job, FM_ROW_JOB_BYTES + 1, 4));
    fake.waits = 0; fake.never_done = 2;
    assert(rows.crew.run(&rows.crew, mark, &job, sizeof job, ROWS));
    assert(!rows.crew.run(&rows.crew, mark, &job, sizeof job, ROWS));
    memset(done, 0, sizeof done);
    assert(!rows.crew.run(&rows.crew, mark, &job, sizeof job, ROWS));
    for (k = 0; k < ROWS; ++k)
        assert(!done[k]);
    puts("frame crew: ok");
    return 0;
}
