/* The crew of CPU0 and core 1 with a core 1 that helps, is not there, never starts, stops in the middle, or is still
 * stepping through its rows when CPU0 has done its own. */
#include "../core_rows.c"
#include <assert.h>

#define ROWS 10u
enum { HELPS, BUSY, NEVER_STARTS, STOPS, SLOW } behavior;
static unsigned int done[ROWS], lanes[ROWS], ticks, dirty, left, slow_waits;
static struct rows_job taken;

unsigned int FM_CoreJobs_ticks(void) { return ++ticks; }
void FM_Core1Caches_drop(void) {}
int (FM_Caches_transfer)(const void *storage, unsigned int bytes, enum FM_CachesKind kind,
                        enum FM_CachesFlags flags)
{
    (void)flags;
    if (kind == FM_CACHES_INVALIDATE) {
        (void)storage, (void)bytes;
        return 1;
    }
    assert(kind == FM_CACHES_CLEAN_INVALIDATE);
    assert(storage == done && bytes == sizeof done), dirty = 0;
    return 1;
}

int FM_CoreJobs_claim(struct FM_CoreJob *c, unsigned int nonce) { c->started = nonce; return FM_CoreJobs_stillLive(c, nonce); }
int FM_CoreJobs_stillLive(struct FM_CoreJob *c, unsigned int nonce)
{
    if (c->live != nonce)
        c->canceled = nonce;
    return c->live == nonce;
}
void FM_CoreJobs_finish(struct FM_CoreJob *c, unsigned int nonce) { c->done = nonce; }

unsigned int (FM_CoreJobs_submit)(struct FM_CoreJob *c, FM_CoreJobFunction function, void *payload, unsigned char length)
{
    assert(function == FM_CoreRows_job && length == sizeof taken && !dirty);
    if (behavior == BUSY || c->outstanding)
        return 0;
    *(unsigned int *)payload = c->live = c->outstanding = ++c->nonce;
    memcpy(&taken, payload, sizeof taken);
    return c->nonce;
}

/* A slow core 1 takes a step in each of two waits and finishes in the third. */
int FM_CoreJobs_wait(struct FM_CoreJob *c, unsigned int nonce, unsigned int budget)
{
    assert(budget && !lanes[0]); /* CPU0's own rows come first, core 1 has the others */
    if (behavior != SLOW)
        return 0;
    if (++slow_waits < 3u) {
        c->started = FM_CoreRows_reached.nonce = nonce;
        ++FM_CoreRows_reached.steps;
        return 0;
    }
    help(&taken);
    c->outstanding = 0;
    return c->done == nonce;
}

int FM_CoreJobs_joinWithin(struct FM_CoreJob *c, unsigned int nonce, unsigned int budget)
{
    (void)budget;
    if (behavior == SLOW) {
        c->live = 0;
        return c->done == nonce ? 1 : -1;
    }
    if (behavior != NEVER_STARTS)
        help(&taken);
    if (behavior == HELPS || behavior == STOPS)
        c->outstanding = 0;
    c->live = 0;
    return c->done == nonce;
}

static void count(const void *job, unsigned int first, unsigned int last, const struct FM_RowLane *lane)
{
    assert(*(const unsigned int *)job == 7u);
    for (; first < last; ++first) {
        if (behavior == STOPS && lane->index && first == 2u)
            FM_CoreRows_core1.live = 0;
        if (!FM_RowLane_live(lane)) {
            ++left;
            return;
        }
        ++done[first];
        lanes[first] = 1u + lane->index;
        dirty = 1;
    }
}

static int rows_done(int how)
{
    const struct FM_RowCrew *crew = FM_CoreRows_on(done, sizeof done, 0, 0);
    const unsigned int job = 7u;
    behavior = how;
    memset(done, 0, sizeof done);
    memset(lanes, 0, sizeof lanes);
    return crew->run(crew, count, &job, sizeof job, ROWS);
}

/* All rows are core 1's, or done at once; nothing is done twice. */
static void check_ahead(void)
{
    const struct FM_RowCrew *crew = FM_CoreRows_ahead(done, sizeof done, 0, 0);
    const unsigned int job = 7u;
    unsigned int i, how;
    assert(FM_CoreRows_finish());
    for (how = HELPS; how <= STOPS; ++how) {
        FM_CoreRows_core1.outstanding = 0;
        behavior = (int)how;
        left = 0;
        memset(done, 0, sizeof done);
        memset(lanes, 0, sizeof lanes);
        assert(crew->run(crew, count, &job, sizeof job, ROWS) && lanes[0] == (how == BUSY));
        assert(FM_CoreRows_finish() == (how != STOPS) && FM_CoreRows_finish());
        for (i = 0; i < ROWS; ++i)
            assert(done[i] == (how != STOPS || i < 2u) && (!done[i] || lanes[i] == (how == HELPS || how == STOPS ? 2u : 1u)));
    }
    FM_CoreRows_core1.outstanding = 0;
}

int main(void)
{
    struct FM_CoreRowsCounts counted;
    unsigned int i, how;
    for (how = HELPS; how <= NEVER_STARTS; ++how) {
        assert(rows_done((int)how));
        for (i = 0; i < ROWS; ++i)
            assert(done[i] == 1u && lanes[i] == (how == HELPS && i < ROWS / 2u ? 2u : 1u));
    }
    FM_CoreRows_core1.outstanding = 0;
    assert(!rows_done(STOPS) && left == 1u); /* rows 0 and 1 are done, and not done again */
    assert(FM_CoreRows_reached.work == count && FM_CoreRows_reached.nonce == FM_CoreRows_core1.started &&
           FM_CoreRows_reached.steps == 3u); /* where core 1 stopped: before row 2 */
    for (i = 0; i < ROWS; ++i)
        assert(done[i] == (i < 2u || i >= ROWS / 2u));
    slow_waits = 0;
    assert(rows_done(SLOW) && slow_waits == 3u); /* waited for while it stepped */
    for (i = 0; i < ROWS; ++i)
        assert(done[i] == 1u && lanes[i] == (i < ROWS / 2u ? 2u : 1u));
    assert(rows_done(HELPS));
    counted = FM_CoreRows_takeCounts();
    assert(counted.helped == 3u && counted.alone == 2u && !FM_CoreRows_takeCounts().helped);
    check_ahead();
    return 0;
}
