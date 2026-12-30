#include "include/target/fm_focal_host_glyph_post.h"
#include "../include/target/fm_focal_host_provider.h"
#include "fm_elapsed.h"
#include "x70_menu.h"

/* The job from its post to its start. */
static void (*volatile waiting)(void);
/* start_job is in the UI task's queue, or runs and has not looked at the engine yet; or it looked, and stock was inside. */
enum { NOT_QUEUED, QUEUED, TURNED_AWAY };
static volatile unsigned int state;
static unsigned int looked_ms;

static void start_job(void);

/* Not before stock has set its font up: the engine refuses every letter until then. Once there, the font stays. */
static void queue_job(void)
{
    if (!FM_FocalHost_fontReady()) return;
    if (__sync_lock_test_and_set(&state, QUEUED) != QUEUED && x70_menu_post(start_job)) state = NOT_QUEUED;
}

static void start_job(void)
{
    void (*job)(void);
    /* The app's turn for stock's tasks. It can sleep, and `uilib` goes on meanwhile: look at the engine only after it. */
    const struct FM_FocalPage *page = FM_FocalHost__scene.page;
    if (waiting && page && page->between_work) page->between_work();
    looked_ms = FM_FocalHost_timestampMs();
    /* Before the look, so that stock leaving just after it queues the job again. */
    state = TURNED_AWAY;
    __sync_synchronize();
    if (waiting && FM_FocalHostXp4_fontInUse()) return;
    job = __sync_lock_test_and_set(&waiting, 0);
    state = NOT_QUEUED;
    if (job) job();
}

void FM_FocalHostXp4_glyphPostWaiting(void)
{
    if (waiting && (state != TURNED_AWAY ||
                    FM_Elapsed_waited(FM_FocalHost_timestampMs(), looked_ms, FM_FOCAL_GLYPH_LOOK_AGAIN_MS))) queue_job();
}

void FM_FocalHostXp4_glyphStockDone(void) { if (waiting) queue_job(); }

void FM_FocalHostXp4_glyphPost(void (*job)(void))
{
    waiting = job;
    __sync_synchronize();
    queue_job();
}
