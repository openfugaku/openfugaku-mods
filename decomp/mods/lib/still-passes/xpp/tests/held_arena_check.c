/* The held arena on a body whose build placed it (held/arena.c): every run has it, also right after a setting changed,
 * before the UI task has sized it, and after focus peaking borrowed it. A run and a loan never hold it together. */
#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include "xpp_still.h"
#include "fm_still_queries.h"
#include "x70_menu.h"
#include "x70_lifetime.h"
#include "x70_settings.h"

volatile unsigned char ui_capture_state;
struct x70_settings_runtime x70_settings_runtime;
static unsigned int need, delays;
static int peaking_answers, queue_full;
void FM_XppStillArenaShareAsked_emit(const struct FM_XppStillArenaShareAsked *asked) { (void)asked; }
static void (*queue[8])(void);
static unsigned int queued;

unsigned int xpp_still_arena_need_parts(unsigned int *without_wide)
{
    if (without_wide)
        *without_wide = need;
    return need;
}
int x70_settings_load_status(const struct x70_settings_file *file) { (void)file; return 1; }
int x70_timer_start(struct x70_timer *timer, unsigned int id, unsigned int ms, void (*tick)(void))
{
    (void)timer; (void)id; (void)ms; (void)tick;
    return 0;
}
int x70_menu_post(void (*callback)(void))
{
    if (queue_full || queued == 8)
        return -1;
    queue[queued++] = callback;
    return 0;
}
static void ui_task(void)
{
    while (queued) {
        void (*callback)(void) = queue[0];
        for (unsigned int k = 1; k < queued; ++k)
            queue[k - 1] = queue[k];
        --queued;
        callback();
    }
}
int dispatch_delay_request(unsigned int milliseconds)
{
    assert(milliseconds);
    ++delays;
    assert(xpp_still_arena_recalled());
    assert(!xpp_still_arena_borrow(64u));       /* no new loan while a run waits */
    if (peaking_answers && delays == 3)
        xpp_still_arena_giveback();
    return 0;
}

static void run(void)
{
    assert(xpp_still_arena_run_begin(XPP_EFFECT_ARENA_BYTES) >= XPP_EFFECT_ARENA_BYTES);
    assert(xpp_effect_arena && !((uintptr_t)xpp_effect_arena & 63u));
    assert(!xpp_still_arena_borrow(64u));
    xpp_still_arena_giveback();                 /* a late give-back does not end the run */
    assert(xpp_arena_state == XPP_ARENA_RUN);
    xpp_still_arena_run_end();
}

int main(void)
{
    /* The setting changed and the shot comes before the UI task has run at all. */
    need = XPP_EFFECT_ARENA_BYTES;
    xpp_still_arena_changed();
    for (int shot = 0; shot < 100; ++shot)
        run();
    ui_task();
    for (int shot = 0; shot < 100; ++shot)
        run();
    ui_task();

    /* The same with the UI queue full: the message that sizes the arena is lost. */
    need = 0;
    xpp_still_arena_changed();
    ui_task();
    assert(!xpp_effect_arena);
    queue_full = 1;
    need = XPP_EFFECT_ARENA_BYTES;
    xpp_still_arena_changed();
    run();
    queue_full = 0;
    xpp_still_arena_changed();
    ui_task();
    assert(!xpp_still_arena_failed);

    /* Focus peaking has it: the run waits until it is back. */
    assert(xpp_still_arena_borrow(XPP_EFFECT_ARENA_BYTES) == xpp_effect_arena);
    assert(!xpp_still_arena_borrow(64u));
    peaking_answers = 1;
    run();
    assert(delays == 3 && !xpp_still_arena_recalled() && !xpp_still_arena_failed);
    ui_task();
    assert(xpp_still_arena_borrow(64u) == xpp_effect_arena);
    xpp_still_arena_giveback();
    assert(xpp_arena_state == XPP_ARENA_IDLE);

    /* Nothing wants it any more: a run that took it before the sync gives it up at the next one. */
    need = 0;
    run();
    xpp_still_arena_changed();
    ui_task();
    assert(!xpp_effect_arena && !xpp_effect_arena_bytes);
    return 0;
}
