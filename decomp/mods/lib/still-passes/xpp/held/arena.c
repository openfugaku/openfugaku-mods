/* lib/still-passes/xpp: the effect arena (include/xpp_still.h "The effect arena").
 *
 * One block from the target's backing (heap/arena_backing.c: the bulk region or stock's heap; dram/arena_dram.c: a fixed
 * block of unused DRAM), taken
 * and given back on the UI task only (xpp_still_arena_sync), held while an arena pass is on;
 * the chain owns it for a run (xpp_still_arena_run_begin/_end), DUAL focus peaking borrows it in live view
 * (xpp_still_arena_borrow/_giveback). The state word (xpp_arena_state) changes only by compare-and-swap, so a
 * run, a loan and a resize never overlap.
 */
#if defined(__arm__) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif
#include "x70mod.h"
#include "x70_menu.h"
#include "x70_lifetime.h"
#include "x70_settings.h"
#include "../include/xpp_still.h"
#include "../include/fm_still_queries.h"
#include <stdint.h>
#include "../include/xpp_still_memory.h"

const struct FM_XppStillArenaPlan FM_XppStillArena_plan = {XPP_EFFECT_ARENA_BYTES, 0};


#define LINE 64u
extern int dispatch_delay_request(unsigned int milliseconds);     /* 0xcca5b8: dly_tsk */
extern volatile unsigned char ui_capture_state;           /* nonzero from S1 until the shot is done */
unsigned char *volatile xpp_effect_arena;
volatile unsigned int xpp_effect_arena_bytes, xpp_arena_state;
volatile unsigned int xpp_still_arena_failed, xpp_still_arena_takes, xpp_still_arena_frees, xpp_still_arena_waits;
/* want: the size the last sync aimed at (0: none wanted); pending: a sync found the arena busy (or a shot under way)
 * and must run again; short_run: a run found it missing or too small (its end retries, keeping what is held);
 * recall: peaking must give the loan back (a run waits, a resize waits) or drop a block of its own. */
static volatile unsigned int want, pending, short_run, recall, posted, retry_posted;
static struct x70_timer settle_timer;   /* while a document is still loading: re-checks every 1 s, then stops */
static void *block;

static int cas(volatile unsigned int *word, unsigned int from, unsigned int to)
{
    return __sync_bool_compare_and_swap(word, from, to);
}

/* ---- Heap work outside the shot window (include/xpp_still.h). ---- */
volatile unsigned int xpp_heap_defer_counts[3];
static void (*volatile deferred[XPP_HEAP_DEFER_SLOTS])(void);
static volatile unsigned int deferred_age[XPP_HEAP_DEFER_SLOTS], drain_posted;

int xpp_heap_window(void)
{
    return ui_capture_state || xpp_still_arena_backing_shot_window();
}

void xpp_heap_defer(void (*callback)(void))
{
    unsigned int k;
    for (k = 0; k < XPP_HEAP_DEFER_SLOTS; ++k)
        if (deferred[k] == callback)
            return;                     /* already waiting */
    for (k = 0; k < XPP_HEAP_DEFER_SLOTS; ++k)
        if (__sync_bool_compare_and_swap(&deferred[k], (void (*)(void))0, callback)) {
            deferred_age[k] = 0;
            ++xpp_heap_defer_counts[0];
            return;
        }
    ++xpp_heap_defer_counts[2];
}

void xpp_heap_post(void (*callback)(void))
{
    if (x70_menu_post(callback))
        xpp_heap_defer(callback);       /* the ui queue is full: the poll runs it later */
}

/* UI task: every deferred callback, once the window is open (each may defer itself again). */
static void drain(void)
{
    unsigned int k;
    void (*callback)(void);
    drain_posted = 0;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    for (k = 0; k < XPP_HEAP_DEFER_SLOTS; ++k) {
        if (xpp_heap_window())
            return;
        if ((callback = deferred[k]) != 0 &&
            __sync_bool_compare_and_swap(&deferred[k], callback, (void (*)(void))0)) {
            ++xpp_heap_defer_counts[1];
            callback();
        }
    }
}

/* lib/settings' timer task, every tick: age the entries, post the drain while any waits and the window is open. */
void xpp_heap_poll(void)
{
    unsigned int k, waiting = 0;
    for (k = 0; k < XPP_HEAP_DEFER_SLOTS; ++k) {
        void (*callback)(void) = deferred[k];
        if (!callback)
            continue;
        if (++deferred_age[k] > XPP_HEAP_DEFER_TICKS &&
            __sync_bool_compare_and_swap(&deferred[k], callback, (void (*)(void))0)) {
            ++xpp_heap_defer_counts[2];
            continue;
        }
        waiting = 1;
    }
    if (waiting && !drain_posted && !xpp_heap_window()) {
        drain_posted = 1;
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        if (x70_menu_post(drain))
            drain_posted = 0;
    }
}

static void install(void *fresh, unsigned int bytes)
{
    block = fresh;
    xpp_effect_arena_bytes = bytes;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    xpp_effect_arena = fresh ? (unsigned char *)(((uintptr_t)fresh + LINE - 1u) & ~(uintptr_t)(LINE - 1u)) : 0;
}

static void drop(void)
{
    void *old = block;
    xpp_effect_arena = 0;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    install(0, 0);
    if (old) {
        xpp_still_arena_backing_give(old);
        ++xpp_still_arena_frees;
    }
}

/* A block of `bytes` (LINE-aligned by install) from the backing, else 0 (counted). UI task. */
static void *take(unsigned int bytes)
{
    void *fresh = xpp_still_arena_backing_take(bytes + LINE - 1u);
    if (!fresh)
        ++xpp_still_arena_failed;
    else
        ++xpp_still_arena_takes;
    return fresh;
}

/* 1 while a started document (SETTINGS.JSN, AF.JSN, RECIPES.JSN) has not loaded or failed yet. */
static int loading(void)
{
    int k;
    for (k = 0; k < x70_settings_runtime.count && k < X70_SETTINGS_MAX_FILES; ++k)
        if (!x70_settings_load_status(x70_settings_runtime.files[k]))
            return 1;
    return 0;
}

static void settle_tick(void)           /* timer task, one shot: posts the sync */
{
    settle_timer.running = 0;           /* a one-shot stock timer that fired is gone (lib/lifetime keeps the flag) */
    xpp_still_arena_changed();
}

static void retry_sync(void);
/* keep: a retry after a run that found the arena short; a block that serves the narrow passes is never given up for
 * a larger one that may not fit (no churn shot after shot), the larger is tried beside it. */
static void arena_sync(int keep)
{
    unsigned int need, base, peaking;
    void *fresh;
    if (xpp_heap_window() || !cas(&xpp_arena_state, XPP_ARENA_IDLE, XPP_ARENA_SYNC)) {
        /* A shot under way (no heap work in the whole shot window), lent or in a run: the run's end or the loan's
         * return posts the sync again, and the deferred retry (xpp_heap_defer) runs it once the window is open
         * even when no later shot or loan comes (every effect OFF, peaking STOCK). */
        pending = 1;
        if (xpp_arena_state == XPP_ARENA_LENT)
            recall = 1;
        xpp_heap_defer(keep ? retry_sync : xpp_still_arena_sync);
        return;
    }
    /* base: the need without MIST FILTER's wide part (the narrow part), the size every fallback keeps. */
    need = xpp_still_arena_need_parts(&base);
    peaking = 0;
    if (need)
        FM_XppStillArenaShareAsked_emit(&(struct FM_XppStillArenaShareAsked){&peaking});
    if (peaking > need)
        need = peaking;
    want = need;
    if (need && !settle_timer.running && loading())
        (void)x70_timer_start(&settle_timer, X70_TIMER_ONESHOT, 1000u, settle_tick);
    pending = 0;
    short_run = 0;
    if (!need) {
        drop();
    } else if (need != xpp_effect_arena_bytes || !xpp_effect_arena) {
        if (keep && xpp_effect_arena && xpp_effect_arena_bytes >= base) {
            void *old = block;
            if ((fresh = take(need)) != 0) {
                install(fresh, need);
                xpp_still_arena_backing_give(old);
                ++xpp_still_arena_frees;
            }
        } else {
            /* The old block goes first (two at once rarely fit), then the size wanted; refused, the base (the
             * narrow part) with peaking's room, then the base alone (MIST FILTER, the wide pass, then sits out). */
            unsigned int narrow = peaking > base ? peaking : base;
            drop();
            if ((fresh = take(need)) != 0)
                install(fresh, need);
            else if (narrow && narrow < need && (fresh = take(narrow)) != 0)
                install(fresh, narrow);
            else if (base && base < need && base < narrow && (fresh = take(base)) != 0)
                install(fresh, base);
        }
    }
    /* Lent (at least the narrow size wanted) and short of peaking's room: peaking drops a heap block of its own (its
     * release posts the next try). */
    recall = need >= XPP_EFFECT_ARENA_BYTES &&
             (!xpp_effect_arena || xpp_effect_arena_bytes < (peaking ? peaking : XPP_EFFECT_ARENA_BYTES));
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    xpp_arena_state = XPP_ARENA_IDLE;
}

void xpp_still_arena_sync(void)
{
    posted = 0;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    arena_sync(0);
}

static void retry(void)
{
    retry_posted = 0;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    arena_sync(1);
}
static void retry_sync(void) { arena_sync(1); }

/* Two hops: the sync is queued behind whatever is queued when the first hop runs, so the settings load's callbacks
 * (each section's tables, decoded in one burst) all come first and the arena is taken once, last, at its final size
 * (taken before a later table, it could not grow past it: x100f-arena camera test C). */
static void requeue(void)
{
    if (x70_menu_post(xpp_still_arena_sync))
        xpp_still_arena_sync();         /* refused (queue full): now, on the UI task */
}

void xpp_still_arena_changed(void)
{
    if (posted)
        return;
    posted = 1;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if (x70_menu_post(requeue)) {
        posted = 0;     /* refused (queue full): the deferred retry runs it */
        xpp_heap_defer(xpp_still_arena_sync);
    }
}

unsigned int xpp_still_arena_run_begin(unsigned int need)
{
    unsigned int waited = 0;
    while (!cas(&xpp_arena_state, XPP_ARENA_IDLE, XPP_ARENA_RUN)) {
        if (waited >= XPP_ARENA_WAIT_MS) {
            ++xpp_still_arena_failed;
            return 0;
        }
        if (!waited)
            ++xpp_still_arena_waits;
        if (xpp_arena_state == XPP_ARENA_LENT)
            recall = 1;
        (void)dispatch_delay_request(10u);
        waited += 10u;
    }
    if ((!xpp_effect_arena || xpp_effect_arena_bytes < need) && xpp_still_arena_backing_placed()) {
        /* A setting changed right before the shot and the UI task has not sized the arena yet. The state is this run's,
         * so no sync or loan holds the block; the run's end posts the sync that settles its size. */
        void *placed = xpp_still_arena_backing_take(need + LINE - 1u);
        if (placed) {
            install(placed, need);
            pending = 1;
        }
    }
    if (!xpp_effect_arena || xpp_effect_arena_bytes < need) {
        /* Refused on the UI task (or a change not synced yet): the passes that need more sit out this shot. */
        ++xpp_still_arena_failed;
        short_run = 1;
        if (!xpp_effect_arena || xpp_effect_arena_bytes < XPP_EFFECT_ARENA_BYTES) {
            xpp_arena_state = XPP_ARENA_IDLE;
            return 0;
        }
    }
    return xpp_effect_arena_bytes;
}

void xpp_still_arena_run_end(void)
{
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if (xpp_arena_state == XPP_ARENA_RUN)
        xpp_arena_state = XPP_ARENA_IDLE;
    if (pending)
        xpp_still_arena_changed();
    else if (short_run && !retry_posted) {
        retry_posted = 1;
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        if (x70_menu_post(retry)) {
            retry_posted = 0;
            xpp_heap_defer(retry_sync);
        }
    }
}

/* Peaking borrows only an arena of at least the narrow size (DUAL raises it to its own need); beside a smaller one
 * it keeps its own block, as without an arena. */
int xpp_still_arena_mode(void)
{
    return want >= XPP_EFFECT_ARENA_BYTES;
}

unsigned char *xpp_still_arena_borrow(unsigned int bytes)
{
    if (pending && !xpp_heap_window())
        arena_sync(0);                  /* a sync deferred by a shot or a run: peaking's tick (UI task) runs it */
    if (want < XPP_EFFECT_ARENA_BYTES || recall || pending || !xpp_effect_arena || xpp_effect_arena_bytes < bytes)
        return 0;
    if (!cas(&xpp_arena_state, XPP_ARENA_IDLE, XPP_ARENA_LENT))
        return 0;
    return xpp_effect_arena;
}

void xpp_still_arena_giveback(void)
{
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if (cas(&xpp_arena_state, XPP_ARENA_LENT, XPP_ARENA_IDLE)) {
        recall = 0;
        if (pending)
            xpp_still_arena_changed();
    }
}

int xpp_still_arena_recalled(void)
{
    return recall != 0;
}

/* A setting read, chosen or recalled can turn a pass on or off. */
static void settings_changed(const struct FM_SettingsChanged *event)
{
    (void)event;
    xpp_still_arena_changed();
}
FM_ON(FM_SettingsChanged, settings_changed);
