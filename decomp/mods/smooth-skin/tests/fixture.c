/* Harness entry for SMOOTH SKIN's still pass: the pass through lib/still-passes' EXR II raster
 * provider, whose split stage goes to exr2/workers. The kernel and cache boundaries below
 * are plain functions the test stubs by name. */
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "x70mod.h"
#include "fm_core_jobs.h"
#include "fm_caches.h"
#include "exr2/picture.h"
#include "still_pass.h"

struct FM_CoreJob x70_still_fused_core1;
volatile unsigned int FM_CoreJobs_refused;

#define BOUNDARY __attribute__((noinline, used))
BOUNDARY unsigned int (FM_CoreJobs_submit)(struct FM_CoreJob *c, FM_CoreJobFunction f, void *p, unsigned char n)
{ (void)c; (void)f; (void)p; (void)n; return 0; }
BOUNDARY int FM_CoreJobs_claim(struct FM_CoreJob *c, unsigned int nonce) { (void)c; (void)nonce; return 1; }
BOUNDARY int FM_CoreJobs_stillLive(struct FM_CoreJob *c, unsigned int nonce) { (void)c; (void)nonce; return 1; }
BOUNDARY void FM_CoreJobs_finish(struct FM_CoreJob *c, unsigned int nonce) { (void)c; (void)nonce; }
BOUNDARY int FM_CoreJobs_wait(struct FM_CoreJob *c, unsigned int nonce, unsigned int t) { (void)c; (void)nonce; (void)t; return 1; }
BOUNDARY int FM_CoreJobs_joinWithin(struct FM_CoreJob *c, unsigned int nonce, unsigned int t) { (void)c; (void)nonce; (void)t; return 0; }
BOUNDARY void FM_Core1Caches_drop(void) {}
BOUNDARY int (FM_Caches_transfer)(const void *p, unsigned int n, enum FM_CachesKind kind,
                                 enum FM_CachesFlags flags) { (void)p; (void)n; (void)kind; (void)flags; return 1; }
BOUNDARY int FM_Caches_transferEnclosing(const void *p, unsigned int n, enum FM_CachesKind kind,
                                        enum FM_CachesFlags flags) { (void)p; (void)n; (void)kind; (void)flags; return 1; }
BOUNDARY bool FM_StillExr2RowsBusy(void) { return false; }
BOUNDARY void *fixture_memory(size_t bytes, size_t alignment) { (void)bytes; (void)alignment; return NULL; }

void *memcpy(void *d, const void *s, size_t n)
{
    unsigned char *o = d;
    const unsigned char *i = s;
    while (n--)
        *o++ = *i++;
    return d;
}

void *memset(void *d, int v, size_t n)
{
    unsigned char *o = d;
    while (n--)
        *o++ = (unsigned char)v;
    return d;
}

static unsigned int status, rows, split_seen, share;
static FM_StillExr2Picture picture;

/* What the picture holds as SMOOTH SKIN's share before the next run, as a split it measured would leave it. */
void fixture_share(uint32_t value)
{
    picture.shares[0].pass = &FM_SmoothSkinStillPass;
    picture.shares[0].share = value;
}
static void *acquire(void *context, size_t bytes, size_t alignment) { (void)context; return fixture_memory(bytes, alignment); }
static void release(void *context, void *memory, FM_StillOutcome outcome) { (void)context; (void)memory; (void)outcome; }
static bool finish(void *context, bool completed) { (void)context; return completed; }
static bool run_split(void *context, struct FM_StillSplitJob *job)
{
    FM_StillExr2Picture *picture = context;
    split_seen = job->split;
    status = FM_StillRunSplitStage(picture->pixels, picture->stride, 2u * picture->width, job, &rows);
    share = job->share;
    return status != 3;
}

/* 0 unchanged, 1 applied, 2 withheld; result: the runner's status, core 1's rows (status 9: no split), the
 * split row and the runner's measured share. The picture, and with it each pass's share, lasts between runs. */
int fixture_run(uint8_t *pixels, uint32_t width, uint32_t height, uint32_t stride, const uint32_t *window,
                int level, int split, uint32_t *result)
{
    static const FM_StillExr2Ops one = {.acquire = acquire, .release = release, .finish = finish};
    static const FM_StillExr2Ops two = {.acquire = acquire, .release = release, .finish = finish,
                                        .run_split = run_split};
    const FM_StillShot shot = {.settings = &level};
    const FM_StillDescription description = {width, height, {window[0], window[1], window[2], window[3]}, 4096, {0, 0, width, height}};
    picture.ops = split ? &two : &one;
    picture.context = &picture;
    picture.pixels = pixels;
    picture.stride = stride;
    picture.width = width;
    picture.height = height;
    status = 9;
    rows = split_seen = share = 0;
    FM_StillResult answer = FM_StillRunExr2Raster(&picture, &FM_SmoothSkinStillPass, &shot, &description);
    result[0] = status;
    result[1] = rows;
    result[2] = split_seen;
    result[3] = share;
    return answer == FM_STILL_APPLIED ? 1 : answer == FM_STILL_WITHHELD ? 2 : 0;
}
