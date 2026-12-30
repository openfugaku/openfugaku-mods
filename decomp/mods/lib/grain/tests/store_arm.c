/* store.c on ARM for test_store.py: spare memory is a bump allocator that takes back its latest block, the caches are
 * coherent, and the test stands in for core 1: it runs the renewal that submit records, between the shot and the
 * next prepare, and answers CPU0's settle as the test sets. */
#include "x70_grain.h"
#include "x70_spare_memory.h"
#include "x70_core1_caches.h"
#include "fm_caches.h"
#include "fm_core_jobs.h"
#include "../grain_shared.h"

static unsigned char spare[0xe0000] __attribute__((aligned(32)));      /* X70 spare range E */
static unsigned int used, latest, before;
unsigned int test_job[16], test_job_bytes;

void *x70_spare_memory_reserve_cached(unsigned int bytes, unsigned int alignment)
{
    unsigned int at = (used + alignment - 1) & ~(alignment - 1);
    if (at + bytes > sizeof spare)
        return 0;
    before = used;
    latest = at;
    used = at + bytes;
    return spare + at;
}
void *x70_spare_memory_reserve(unsigned int bytes, unsigned int alignment)
{
    return x70_spare_memory_reserve_cached(bytes, alignment);
}
/* A planned buffer (FM_PLAN_RESERVE): the fixture has no build-time places, so its spare block. */
void *x70_spare_memory_reserve_planned(struct fm_memory_place *places, unsigned int count, unsigned int bytes,
                                       unsigned int alignment, unsigned int view)
{
    (void)places; (void)count; (void)view;
    return x70_spare_memory_reserve_cached(bytes, alignment);
}
/* Only the latest block is taken back. */
void x70_spare_memory_release(void *storage)
{
    if (storage == spare + latest && used > latest)
        used = before, latest = before;
}
void FM_Core1Caches_drop(void) {}
int (FM_Caches_transfer)(const void *storage, unsigned int bytes, enum FM_CachesKind kind,
                        enum FM_CachesFlags flags)
{
    (void)storage; (void)bytes; (void)kind; (void)flags;
    return 1;
}

unsigned int (FM_CoreJobs_submit)(struct FM_CoreJob *c, FM_CoreJobFunction function, void *payload, unsigned char length)
{
    static unsigned int nonce;
    unsigned int *words = payload, i;
    (void)c; (void)function;
    if (length > sizeof test_job)
        return 0;
    words[0] = ++nonce;                    /* as lib/core1-job: the payload starts with its nonce */
    for (i = 0; i < length / 4u; ++i)
        test_job[i] = words[i];
    test_job_bytes = length;
    return nonce;
}
int FM_CoreJobs_claim(struct FM_CoreJob *c, unsigned int nonce) { (void)c; (void)nonce; return 1; }
void FM_CoreJobs_finish(struct FM_CoreJob *c, unsigned int nonce) { (void)c; (void)nonce; }
int FM_CoreJobs_wait(struct FM_CoreJob *c, unsigned int nonce, unsigned int ticks) { (void)c; (void)nonce; (void)ticks; return 1; }
/* The test's core 1 in CPU0's settle. test_join: 1 the claimed job ran (the test ran it first), 0 never claimed,
 * so canceled, -1 its step count stood still. test_quarantined: what FM_CoreJobs_quarantined answers. Each settle
 * is counted. */
int test_join = 1, test_quarantined;
/* The tests set the stubs' words through this: the image itself cannot be written between calls. */
void test_set(unsigned int *word, unsigned int value) { *word = value; }
unsigned int test_settles, test_steps;
int FM_CoreJobs_joinMoving(struct FM_CoreJob *c, unsigned int nonce, unsigned int still_ticks)
{
    (void)c; (void)nonce; (void)still_ticks;
    ++test_settles;
    if (test_join < 0)
        test_quarantined = 1;
    return test_join;
}
void FM_CoreJobs_step(struct FM_CoreJob *c, unsigned int nonce) { (void)c; (void)nonce; ++test_steps; }
int FM_CoreJobs_quarantined(struct FM_CoreJob *c) { (void)c; return test_quarantined; }

/* The compiler's division, which a mod build links from the firmware. */
unsigned int __aeabi_uidiv(unsigned int n, unsigned int d)
{
    unsigned int q = 0, r = 0;
    int i;
    for (i = 31; i >= 0; --i) {
        r = r << 1 | (n >> i & 1u);
        if (r >= d) {
            r -= d;
            q |= 1u << i;
        }
    }
    return q;
}
int __aeabi_idiv(int n, int d)
{
    unsigned int q = __aeabi_uidiv(n < 0 ? -(unsigned int)n : (unsigned int)n,
                                   d < 0 ? -(unsigned int)d : (unsigned int)d);
    return (int)((n < 0) != (d < 0) ? -q : q);
}

/* The law's own LARGE taps at both strengths: the fixture is no body's JPEG path. */
unsigned int grain_large_taps(unsigned int soft, short taps[3])
{
    (void)soft;
    taps[0] = GRAIN_X100VI_LARGE_K0;
    taps[1] = GRAIN_X100VI_LARGE_K1;
    taps[2] = GRAIN_X100VI_LARGE_K2;
    return 256u;
}
