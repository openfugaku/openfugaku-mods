/* UI-owned, event-queued conversion-window preparation. */
#include "x70mod.h"
#include "x70_menu.h"
#include "target_cache.h"

extern volatile unsigned char ui_mode;
extern unsigned int dispatch_current_task(void);

struct snap_target_cache {
    unsigned int context, iris, native_context, working, ready;
    struct FM_FocusXppWindowCheck check;
    struct FM_FocusXppReferenceWindow window;
};
static struct snap_target_cache cache;

/* The physical-Q integration observes every provider phase on task1. Lens
 * lifecycle metadata belongs to the lens task; this cache never writes it. */
static int rec_ui(void) { return ui_mode == 3 && dispatch_current_task() == 1; }
static int same_key(const struct FM_FocusXppFrameSample *sample)
{
    return cache.context == sample->context && cache.iris == sample->frame.iris &&
        cache.native_context == sample->frame.context;
}
static int compatible(const struct FM_FocusXppFrameSample *first,
                      const struct FM_FocusXppFrameSample *second)
{
    return first->context == second->context && first->frame.iris == second->frame.iris &&
        first->frame.context == second->frame.context;
}
static int begin(const struct FM_FocusXppFrameSample *sample)
{
    struct FM_FocusXppWindowCheck check;
    struct FM_FocusXppFrameSample confirmed;
    int accepted = FM_FocusXpp_windowBegin(&check, &sample->frame);
    if (!rec_ui()) return 0;
    if (!accepted || !FM_FocusXpp_frameSnapshot(&confirmed) ||
        !compatible(sample, &confirmed)) {
        if (rec_ui()) cache.working = cache.ready = 0;
        return 0;
    }
    if (!rec_ui()) return 0;
    cache.context = confirmed.context;
    cache.iris = confirmed.frame.iris;
    cache.native_context = confirmed.frame.context;
    cache.check = check;
    cache.ready = 0;
    cache.working = 1;
    return 1;
}

static void advance(void);
static void schedule(void)
{
    /* Consult the actual queue instead of latching a private queued bit. If
     * an event drains outside REC, a later REC request can resume the job. */
    if (!xpp_menu_post_pending(advance)) (void)x70_menu_post_continuation(advance);
}
static void advance(void)
{
    struct FM_FocusXppFrameSample before, after;
    struct FM_FocusXppWindowCheck check;
    struct FM_FocusXppReferenceWindow window;
    int result;
    if (!rec_ui() || !FM_FocusXpp_frameSnapshot(&before)) return;
    if ((!same_key(&before) || (!cache.working && !cache.ready)) && !begin(&before)) return;
    if (!cache.working || !rec_ui()) return;
    /* Native conversion calls run against a local copy. A changed mode or
     * calibration cannot partially publish a check or its completed window. */
    check = cache.check;
    result = FM_FocusXpp_windowStep(&check, &window);
    if (!rec_ui()) return;
    if (!FM_FocusXpp_frameSnapshot(&after) || !compatible(&before, &after)) {
        if (rec_ui()) cache.working = cache.ready = 0;
        return;
    }
    if (!rec_ui()) return;
    cache.check = check;
    if (result < 0) { cache.working = cache.ready = 0; return; }
    if (result > 0) {
        cache.window = window;
        cache.working = 0;
        cache.ready = 1;
    } else schedule();
}

int FM_FocusXpp_targetSnapshot(struct FM_FocusXppTargetSample *sample)
{
    struct FM_FocusXppFrameSample before, after;
    struct FM_FocusXppTargetSample candidate;
    if (!sample || !rec_ui() || !FM_FocusXpp_frameSnapshot(&before)) return 0;
    if (!same_key(&before) || (!cache.working && !cache.ready)) {
        if (!begin(&before)) return 0;
    }
    if (!rec_ui()) return 0;
    if (!cache.ready) { schedule(); return 0; }
    candidate.window = cache.window;
    if (!FM_FocusXpp_frameSnapshot(&after) || !compatible(&before, &after) ||
        !same_key(&after) || !rec_ui()) return 0;
    candidate.lens = after;
    *sample = candidate;
    return 1;
}


static void prepare_ui(void)
{
    struct FM_FocusXppTargetSample sample;
    /* Reuse the consumer's frame rechecks and coalesced bounded job. All
     * native work remains on UI; a stale hint can publish no lens sample. */
    (void)FM_FocusXpp_targetSnapshot(&sample);
}

int FM_FocusXpp_targetPrepare(void)
{
    /* The shared queue accepts ThreadX producers. Do not inspect its UI-only
     * pending API or touch the UI-owned cache from the lens task. Repeated
     * replies can fill only the existing bounded queue; no private queued
     * flag survives a refused transport or a callback drained in another mode. */
    if (ui_mode != 3) return -1;
    return x70_menu_post(prepare_ui);
}
