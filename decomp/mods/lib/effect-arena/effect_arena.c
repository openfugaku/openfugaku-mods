/* The still passes' shared working arena (include/x70_effect_arena.h). */
#include "fm_work.h"
#include "fm_event.h"
#include "x70mod.h"
#include "fm_caches.h"
#include "x70_core1_caches.h"
#include "fm_log.h"
#include "x70_lifetime.h"
#include "x70_effect_arena.h"
#include "fm_camera_state.h"
#include "effect_arena_target.generated.h"

unsigned char *x70_effect_arena FM_CROSS_CORE;
X70_SHARED unsigned int x70_effect_arena_failed;
X70_SHARED unsigned int x70_effect_arena_acquired, x70_effect_arena_returned;

/* The arena pointer and transition flag change under this lock (IRQs off on
 * this core, then a spinlock): takes run on the metadata task, returns there
 * or on the work task, on either core. Reservation and return themselves run
 * outside it, with `moving` set. */
static X70_SHARED volatile unsigned int busy, moving;

static unsigned int enter(void)
{
    unsigned int cpsr;
    __asm__ volatile("mrs %0, cpsr\n\tcpsid i" : "=r"(cpsr) :: "memory");
    while (__sync_lock_test_and_set(&busy, 1)) {}
    return cpsr;
}
static void leave(unsigned int cpsr)
{
    __sync_lock_release(&busy);
    __asm__ volatile("msr cpsr_c, %0" :: "r"(cpsr) : "memory");
}

/* TEARDOWN returns a held arena (lib/lifetime) once no still run uses it. */
static int hold;
static int stop(void *unused);
static unsigned int release_returned(void);

/* A still run may be using the arena. */
static volatile int running;

/* Reserve the whole arena for this still run; 1 when held. */
/* Core 1's jobs read the arena's place: cleaned where it is set (decomp/mods/CROSS_CORE.md). */
FM_CORE1_INPUT(x70_effect_arena, acquire);
static __attribute__((noinline)) int acquire(void)
{
    unsigned int cpsr = enter();
    unsigned char *storage;
    if (x70_effect_arena || moving) {
        int held = x70_effect_arena != 0;
        leave(cpsr);
        return held;
    }
    moving = 1;
    leave(cpsr);
    storage = x70_effect_arena_reserve(X70_EFFECT_ARENA_BYTES);
    /* Core 1 retires its copies of the arena when it claims a job (lib/core1-caches). */
    if (storage && !x70_core1_caches_register(storage, X70_EFFECT_ARENA_BYTES)) {
        x70_effect_arena_unreserve(storage);
        storage = 0;
    }
    cpsr = enter();
    x70_effect_arena = storage;
    moving = 0;
    leave(cpsr);
    FM_Caches_transfer(&x70_effect_arena, FM_CROSS_CORE_LINE, FM_CACHES_CLEAN, FM_CACHES_NONE);
    if (storage) {
        ++x70_effect_arena_acquired;
        hold = x70_lifetime_hold(stop, 0);
    }
    else if (!x70_effect_arena_failed++)
        FM_Log_text("effect arena: no working memory, effects off", X70_EFFECT_ARENA_BYTES);
    return storage != 0;
}

/* Return the arena while no still run can be using it and no stalled core-1
 * job may still write it; a refused return is retried at the next still run's
 * end or camera mode change. */
static void release(void)
{
    unsigned int cpsr = enter();
    unsigned char *storage = x70_effect_arena;
    if (!storage || moving || running || release_returned()) {
        leave(cpsr);
        return;
    }
    x70_effect_arena = 0;
    moving = 1;
    leave(cpsr);
    x70_core1_caches_unregister(storage);
    x70_effect_arena_unreserve(storage);
    ++x70_effect_arena_returned;
    if (hold > 0)
        x70_lifetime_release(hold);
    hold = 0;
    cpsr = enter();
    moving = 0;
    leave(cpsr);
}

static int stop(void *unused)
{
    (void)unused;
    release();
    return x70_effect_arena ? X70_LIFETIME_BUSY : 0;
}

void x70_effect_arena_return(void)
{
    release();
}

/* The still run's passes are done before stock compresses its shot: return
 * the arena here, synchronously, so stock's encode never waits on it. A
 * resource-set change (camera mode) must not find it held either.
 *
 * A burst frame keeps it for the next frame instead: stock's continuous
 * drive takes the freed block between frames (X-E2S kit 154c, 2026-12-10:
 * CL frames 2-11 found no working memory, HALATION status 7, every pass on
 * CPU0 alone). The next single shot's end, leaving REC and TEARDOWN return
 * it, as does a body whose storage stock can take away inside REC (the X70's
 * recording resource set, x70-110/reserve.c). The cost: it stays held while
 * idle in REC after a burst until one of those; return it on a burst-end
 * signal once a body publishes one. */
static volatile int bursting;

void x70_effect_arena_run_begins(void)
{
    running = 1;
}

void x70_effect_arena_run_ended(int burst)
{
    running = 0;
    bursting = burst;
    if (!bursting)
        release();
}

static void camera_state_changed(void)
{
    if (bursting && FM_CameraState_mode() == FM_CAMERA_STATE_REC)
        return;
    bursting = 0;
    release();
}
FM_WORK_DEFINE(return_work, camera_state_changed, FM_PHASE_MAIN);
FM_ON_WORK(FM_CameraStateChanged, return_work);

_Static_assert(X70_EFFECT_ARENA_BYTES % X70_EFFECT_ARENA_LINE == 0, "whole lines");
/* The slices hold rows of the body's widest still plane (the located STILL_PLANE pitch). */
_Static_assert(EFFECT_ARENA_STILL_PLANE_MAX_PITCH <= 9888u, "the layout holds rows of this body's still plane");
/* Ranges a stalled core-1 job may still write: one per owner at most (a
 * stalled state never submits again), so five entries. For tests and bug
 * reports: the refusal count, and the latest refused owner and the owner
 * whose quarantine refused it. */
#define QUARANTINES 8
static struct { unsigned int owner, start, end; struct FM_CoreJob *core1; } quarantined[QUARANTINES];
static unsigned int quarantine_count;
X70_SHARED unsigned int x70_effect_arena_refusals, x70_effect_arena_refused_owner, x70_effect_arena_refused_by;
X70_SHARED unsigned int x70_effect_arena_quarantines;
X70_SHARED unsigned int x70_effect_arena_releases;

/* Drop the entries whose core-1 job core 1 has since returned from; the
 * number still quarantined. Called with the lock held. */
static unsigned int release_returned(void)
{
    unsigned int i, kept = 0;
    for (i = 0; i < quarantine_count; ++i) {
        if (quarantined[i].core1 && !FM_CoreJobs_quarantined(quarantined[i].core1)) {
            ++x70_effect_arena_releases;
            FM_Log_text("effect arena: core-1 quarantine released", quarantined[i].owner);
            continue;
        }
        quarantined[kept++] = quarantined[i];
    }
    quarantine_count = kept;
    return kept;
}

void *x70_effect_arena_take(unsigned int owner, unsigned int offset, unsigned int bytes)
{
    unsigned int i;
    /* A slice is whole lines: core 1 and CPU0 maintain it by line (lib/caches refuses part of one). */
    if (offset > X70_EFFECT_ARENA_BYTES || bytes > X70_EFFECT_ARENA_BYTES - offset ||
        ((offset | bytes) & (X70_EFFECT_ARENA_LINE - 1)))
        return 0;
    /* The first take of a still run reserves the arena. */
    if (!acquire())
        return 0;
    release_returned();
    for (i = 0; i < quarantine_count; ++i)
        if (quarantined[i].owner != owner && offset < quarantined[i].end && quarantined[i].start < offset + bytes) {
            ++x70_effect_arena_refusals;
            x70_effect_arena_refused_owner = owner;
            x70_effect_arena_refused_by = quarantined[i].owner;
            FM_Log_text("effect arena: effect skipped, core-1 quarantine", owner << 8 | quarantined[i].owner);
            return 0;
        }
    FM_Caches_transfer(x70_effect_arena + offset, bytes, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    return x70_effect_arena + offset;
}

void x70_effect_arena_quarantine(unsigned int owner, const void *storage, unsigned int bytes,
                                 struct FM_CoreJob *core1)
{
    unsigned int start = (unsigned int)storage - (unsigned int)x70_effect_arena, i;
    if (!x70_effect_arena || (unsigned int)storage < (unsigned int)x70_effect_arena || start >= X70_EFFECT_ARENA_BYTES || !bytes)
        return;
    if (bytes > X70_EFFECT_ARENA_BYTES - start)
        bytes = X70_EFFECT_ARENA_BYTES - start;
    for (i = 0; i < quarantine_count; ++i)
        if (quarantined[i].owner == owner && quarantined[i].start == start)
            return;
    ++x70_effect_arena_quarantines;
    FM_Log_text("effect arena: core-1 buffers quarantined", owner);
    if (quarantine_count == QUARANTINES) {
        /* Never expected (one entry per owner): quarantine everything. */
        quarantined[QUARANTINES - 1].owner = 0;
        quarantined[QUARANTINES - 1].start = 0;
        quarantined[QUARANTINES - 1].end = X70_EFFECT_ARENA_BYTES;
        quarantined[QUARANTINES - 1].core1 = 0;       /* never released */
        return;
    }
    quarantined[quarantine_count].owner = owner;
    quarantined[quarantine_count].start = start;
    quarantined[quarantine_count].end = start + bytes;
    quarantined[quarantine_count].core1 = core1;
    ++quarantine_count;
}
