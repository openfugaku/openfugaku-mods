#pragma GCC target("general-regs-only")
#if XPP_THUMB_MODS
#pragma no_long_calls
#endif
#include <stddef.h>

#include "fm_live_schedule.h"
#include "gen/live_view_looks_xpp_target.generated.h"
#include "../include/fm_live_view_looks.h"
#if !FM_LV3D_STREAM
#include "fm_lv3d_product.h"
#include "fm_lut_engine.h"
#include "live_effects.h"
#endif
#include "fm_tasks.h"
#include "fm_tasks_lifetime.h"
#include "fm_xpp_graphics_lease.h"
#include "xpp_gl.h"
#include "xpp_live_view_handoff.h"
#include "lut3d.h"
#include "profile.h"
#include "worker.h"
#include "fm_caches.h"
#include "x70_lifetime.h"
#include "x70_menu.h"
#include "x70mod.h"

extern const volatile unsigned char ui_mode, ui_capture_state, ui_capture_block, raw_backup_flag;
extern const volatile unsigned char menu_open;
extern volatile unsigned int kernel_tick_count;
extern char movie_drive[];
extern void FM_Lv3dTaskEntry(void *);
/* The EVF external planes: DRAM stock does not use, located by the target
 * that qualified them (X-T20 2.11); a body without them cannot link this.
 * Each range holds two planes. The second and third ranges lie in stock
 * Digital Split Image surfaces that stock never wrote, and are used only
 * while MF ASSIST cannot start the split image. */
extern unsigned char xpp_lv3d_evf_external_planes[];
extern unsigned char xpp_lv3d_evf_external_planes_2[];
extern unsigned char xpp_lv3d_evf_external_planes_3[];
extern unsigned int *volatile xpp_l1_table_ptr;
/* Stock's shared system clock request: the lowest level any client holds wins,
 * 0 is the fastest and 6 is no request. Call from a task. */
#if XPP_THUMB_MODS
#pragma long_calls
#endif
extern int xpp_clock_request_level(unsigned int client, unsigned int level) __attribute__((long_call));
#if XPP_THUMB_MODS
#pragma no_long_calls
#endif
extern volatile unsigned char input_settings[];

enum {
    LCD_PLANE_BYTES = FM_LV3D_WIDTH * FM_LV3D_ROWS * 2,
    EVF_PLANE_BYTES = FM_LV3D_EVF_WIDTH * FM_LV3D_EVF_ROWS * 2,
    EXTERNAL_PLANES = FM_LV3D_EXTERNAL_PLANES,
    CACHE_LINE = 64, NODES = 17 * 17 * 17,
    REC_MODE = 3, PLAY_MODE = 4, SETUP_REC_MODE = 5, CAPTURE_S1 = 1, CAPTURE_S2 = 2, CAPTURE_CONTINUOUS = 5, MOVIE_DRIVE = 0x2c,
    RING_START = LIVE_VIEW_LOOKS_XPP_LV3D_RING_START,
    RING_STRIDE = LIVE_VIEW_LOOKS_XPP_LV3D_RING_STRIDE,
    RING_SLOTS = LIVE_VIEW_LOOKS_XPP_LV3D_RING_SLOTS,
    /* Contiguous room kept for a Focal open: its 2 MiB GL backing texture and
     * its LCD scanout lease (two 1024x480 RGB565 images plus 64 bytes). The
     * lease itself asks for draw room behind it and makes the stream shed
     * planes when that is missing. A round 4 MiB refused the sixth plane
     * after the Fn picker closed by 38 KB (emulator), leaving five. */
    GRAPHICS_HEADROOM = 2 * 1024 * 1024 + 2 * 1024 * 480 * 2 + 64,
    RESERVE_RETRY_TICKS = 10,
    NEUTRAL_RETRY_TICKS = 10,
    EXTERNAL_RANGES = 3,
    /* input_settings index of MF ASSIST: 1 is DIGITAL SPLIT IMAGE. */
    MF_ASSIST = 0x4f5, MF_ASSIST_SPLIT = 1,
    PICKER_RETRY_TICKS = 8,
    /* How long an announced page (xpp_gl_page_due_record) is waited for. */
    PAGE_DUE_TICKS = 300,
    /* 26 ms at the measured 526 MHz core clock. */
    SLOW_JOB_CYCLES = 13700000,
};
enum { IDLE, POSTED, WORKING, READY, MAINTENANCE, HANDOFF };
enum { RESERVE = 1, RELEASE, RESERVE_EXTRA, RELEASE_EXTRA, RELEASE_PLAY };
enum { BASE_PLANES = 3, EXTRA_PLANES = FM_LIVE_MAX_PLANES - BASE_PLANES };
enum { PICKER_KEEP, PICKER_YIELD, PICKER_REORDERED };
/* A client number no stock caller uses (target symbol xpp_clock_request_level). */
enum { CLOCK_CLIENT = 5, CLOCK_FASTEST = 0, CLOCK_NO_REQUEST = 6 };
enum { CLOCK_CHECK_MS = 500, CLOCK_IDLE_TICKS = 100 };
/* Stock shows its own buffer this long after the last live-view frame. */
enum { SETUP_RELEASE_TICKS = 10 };

#define FM_READ(value) __atomic_load_n(&(value), __ATOMIC_ACQUIRE)
#define FM_WRITE(value, data) __atomic_store_n(&(value), (data), __ATOMIC_RELEASE)

static X70_SHARED struct FM_LiveSchedule schedule;
struct StreamJob {
    struct FM_LiveJob frame;
    unsigned int state, generation, revision, gray;
};
static X70_SHARED struct StreamJob jobs[2];
static X70_SHARED unsigned int state, generation, stock_sequence;
/* The newest complete stock frame in the terms a submitted job uses, so a
 * queued job can start on it instead of the frame it was bound to when it
 * was submitted. stream_step writes it on the display core inside a seqlock;
 * the worker reads it once when it starts the job. */
struct LatestFrame {
    struct FM_LiveJob frame;
    unsigned int generation;
};
static X70_SHARED struct LatestFrame latest_frame;
static X70_SHARED unsigned int latest_seq;
static const struct StreamJob *rendering;
static X70_SHARED unsigned int management, neutral_request, requested_revision;
X70_SHARED unsigned int FM_Lv3dWorkerStarted;
static X70_SHARED unsigned int worker_claimed;
static unsigned int restoring, restore_ticket, restore_queued, ring_menu, prior_neutral;
static unsigned int stream_evf, lease_evf;
static unsigned int picker_order, picker_tick, picker_failures, picker_planes = BASE_PLANES;
static unsigned int reserve_tick = 0u - RESERVE_RETRY_TICKS;
static unsigned int neutral_tick;
static FM_TaskId worker;
static unsigned char worker_stack[8192]
    X70_DATA_REGION_ZERO(lv3d_worker_stack) __attribute__((aligned(8)));
static struct FM_XppLiveViewFrame output_descriptor;

struct Counters {
    unsigned int frames, submitted, busy, late, rendered, shown, inactive;
};

X70_SHARED struct Counters FM_Lv3dCounters;
X70_SHARED unsigned int FM_Lv3dSubmitReasons[FM_LIVE_SUBMIT_NO_PLANE + 1];
X70_SHARED unsigned int FM_Lv3dAgeTwo, FM_Lv3dHandoffBusy;
X70_SHARED struct FM_Lv3dTiming FM_Lv3dBandTicks[BAND_PHASES];
X70_SHARED unsigned int FM_Lv3dLateReasons[LATE_REASONS - 1];
X70_SHARED unsigned int FM_Lv3dRestoreTick, FM_Lv3dRingLength;
X70_SHARED unsigned int FM_Lv3dSource, FM_Lv3dShownSource, FM_Lv3dShownRevision;
X70_SHARED unsigned int FM_Lv3dFront, FM_Lv3dLease, FM_Lv3dLeaseEpoch, FM_Lv3dPlaneCount;
X70_SHARED unsigned int FM_Lv3dExtraLease[EXTRA_PLANES];
X70_SHARED unsigned int FM_Lv3dMisses, FM_Lv3dHeld, FM_Lv3dPublicationTick, FM_Lv3dFirstStreamTick;
X70_SHARED unsigned int FM_Lv3dTaskRuns, FM_Lv3dTaskCore;
X70_SHARED unsigned int FM_Lv3dRebinds;
/* Leases given back to the pool from PLAY. */
X70_SHARED unsigned int FM_Lv3dPlayReleases, FM_Lv3dSetupReleases;
/* Queued jobs dropped at their start because they could not finish in time. */
X70_SHARED unsigned int FM_Lv3dLateStarts;
/* Nonzero while the EVF lease is the six external planes and no pool memory. */
X70_SHARED unsigned int FM_Lv3dEvfAllExternal;
X70_SHARED int FM_Lv3dTaskError;
X70_SHARED unsigned int *FM_Lv3dOutput;

#if FM_LV3D_STREAM
#include "lut_engine.h"
X70_SHARED unsigned int FM_Lv3dArm, FM_Lv3dCore0, FM_Lv3dRevision;
X70_SHARED unsigned int FM_Lv3dNeutralRevision, FM_Lv3dNeutralRequested, FM_Lv3dPublicationRevision;
X70_SHARED unsigned int FM_Lv3dLimitPlanes;
static unsigned int test_nodes[2][NODES] X70_DATA_REGION_ZERO(lv3d_test_nodes);
static struct x70_timer poll_timer;

static unsigned int request(unsigned int *neutral)
{
    *neutral = FM_READ(FM_Lv3dNeutralRevision);
    return FM_READ(FM_Lv3dArm) == 2 && lut_engine_active()
        ? FM_READ(FM_Lv3dRevision) : 0;
}

static unsigned int publication(unsigned int *tick)
{
    unsigned int revision = FM_READ(FM_Lv3dPublicationRevision);
    if (revision && revision != schedule.neutral) *tick = kernel_tick_count;
    else if (schedule.published) *tick = schedule.publication_tick;
    else *tick = kernel_tick_count;
    return revision;
}

static void request_neutral(const unsigned int *request)
{
    unsigned int neutral = FM_READ(*request);
    if (neutral) FM_WRITE(FM_Lv3dNeutralRequested, neutral);
}

static int suspend(void) { return 0; }
static int restore(unsigned int *ticket) { (void)ticket; return 0; }
static int native_published(unsigned int ticket, unsigned int *tick) { (void)ticket; (void)tick; return 0; }
static const unsigned int *pin(unsigned int revision) { return test_nodes[revision & 1u]; }
static void unpin(void) {}
#else
static unsigned int request(unsigned int *neutral)
{
    if (FM_LiveEffects_overLut()) {
        const unsigned int look = FM_LiveEffects_request(neutral);
        if (look) return look;
    }
    return FM_Lv3dProduct_request(neutral, FM_LiveEffects_request);
}
static const unsigned int *pin(unsigned int revision)
{
    return FM_Lv3dProduct_pin(revision, FM_LiveEffects_pin);
}
#define publication FM_Lv3dProduct_publication
#define request_neutral FM_Lv3dProduct_neutral
#define suspend FM_Lv3dProduct_suspend
#define restore FM_Lv3dProduct_restore
#define native_published FM_Lv3dProduct_restored
#define unpin FM_Lv3dProduct_unpin
#endif

static int rec(void)
{
    unsigned int capture = ui_capture_state;
    return ui_mode == REC_MODE && capture != CAPTURE_S2 && capture != CAPTURE_CONTINUOUS &&
           !ui_capture_block && !raw_backup_flag && (unsigned char)movie_drive[0] != MOVIE_DRIVE;
}

#if !FM_LV3D_STREAM
static int keep_lease(void)
{
    unsigned int neutral;
    return stream_evf == lease_evf && picker_order != PICKER_YIELD && rec() && request(&neutral);
}
#endif

static int display_descriptor(unsigned int evf, const struct FM_XppLiveViewFrame *desc)
{
    unsigned int width = evf ? FM_LV3D_EVF_WIDTH : FM_LV3D_WIDTH;
    unsigned int rows = evf ? FM_LV3D_EVF_ROWS : FM_LV3D_ROWS;
    /* Both units share the stock source ring. The EVF centers its 682 rows
     * within a 768-row output. See focus-peaking/xpp/xt20-handoff.md. */
    return desc->kind == width && desc->extent == rows && desc->stride == width &&
           !desc->horizontal && !desc->vertical && desc->width == rows &&
           desc->height == width && !desc->target_x && desc->target_y == (evf ? 43 : 0) &&
           desc->reverse_x == 1 && desc->reverse_y == 1 &&
           desc->enabled == 1 && desc->flag_2b == 1 && !desc->offset;
}

static unsigned int plane_bytes(void)
{
    return lease_evf ? EVF_PLANE_BYTES : LCD_PLANE_BYTES;
}

static unsigned char *external_range(unsigned int range)
{
    return range == 0 ? xpp_lv3d_evf_external_planes
         : range == 1 ? xpp_lv3d_evf_external_planes_2 : xpp_lv3d_evf_external_planes_3;
}

/* Plane p of the all-external EVF set: two planes in each range. */
static unsigned int external_plane(unsigned int plane)
{
    return (unsigned int)external_range(plane / EXTERNAL_PLANES) +
           plane % EXTERNAL_PLANES * (unsigned int)EVF_PLANE_BYTES;
}

static unsigned int plane_address(unsigned int plane)
{
    if (FM_READ(FM_Lv3dEvfAllExternal)) return external_plane(plane);
    if (plane < BASE_PLANES) return FM_READ(FM_Lv3dLease) + plane * plane_bytes();
    return FM_READ(FM_Lv3dExtraLease[plane - BASE_PLANES]);
}

static int in_range(unsigned int address, unsigned int range)
{
    unsigned int base = (unsigned int)external_range(range);
    return base && address >= base &&
           address < base + EXTERNAL_PLANES * (unsigned int)EVF_PLANE_BYTES;
}

/* True for a plane base inside an EVF external range, whatever its state:
 * such a plane was never reserved from the graphics pool and is never given
 * back to it. */
static int external(unsigned int address)
{
    for (unsigned int range = 0; range < EXTERNAL_RANGES; ++range)
        if (in_range(address, range)) return 1;
    return 0;
}

/* The worker cleans the bands it stores in a cached external plane. */
int FM_Lv3dExternalPlane(unsigned int address)
{
    return external(address);
}

/* A range is usable only when every MiB of it is a valid section or
 * supersection in the live first-level table, VA == PA, privileged
 * read/write, Normal memory with bits 8..5 zero. RAM only: a copy of
 * lib/still-passes xpp_still_mapped_rw (chain.c) over the fixed range. */
static int range_mapped(unsigned int range)
{
    const unsigned int *l1 = xpp_l1_table_ptr;
    unsigned int address = (unsigned int)external_range(range);
    unsigned int last = address + EXTERNAL_PLANES * (unsigned int)EVF_PLANE_BYTES - 1u;
    if (!address || !l1 || ((unsigned int)l1 & 0x3fffu) || (unsigned int)l1 < 0x00040000u ||
        (unsigned int)l1 >= 0x02c00000u)
        return 0;
    for (unsigned int mb = address >> 20; mb <= last >> 20; ++mb) {
        unsigned int d = l1[mb], tex = (d >> 12) & 7u, cb = (d >> 2) & 3u, pa;
        if ((d & 2u) == 0)
            return 0;
        pa = (d & (1u << 18)) ? ((d & 0xff000000u) | (mb << 20 & 0x00f00000u)) : (d & 0xfff00000u);
        if (pa != mb << 20 || (d & (1u << 15)) || ((d >> 10) & 3u) == 0 || (d & 0x1e0u))
            return 0;
        if (!((tex & 4u) || (tex == 1u && cb == 0u) || (tex == 0u && (cb & 2u))))
            return 0;
    }
    return 1;
}

static int external_mapped(void)
{
    return range_mapped(0);
}

/* All six EVF planes outside the pool: every range mapped and MF ASSIST not
 * DIGITAL SPLIT IMAGE (the split image owns surfaces around ranges 2 and 3;
 * its writes can start before its state bytes, so the setting decides). */
static int all_external_allowed(void)
{
    if (input_settings[MF_ASSIST] == MF_ASSIST_SPLIT) return 0;
    for (unsigned int range = 0; range < EXTERNAL_RANGES; ++range)
        if (!range_mapped(range)) return 0;
    return 1;
}

/* Planes the graphics pool holds now: external planes were never its memory
 * and cannot be given back to a Focal draw. */
static unsigned int pool_planes(void)
{
    unsigned int count = FM_READ(FM_Lv3dPlaneCount);
    for (unsigned int slot = 0; slot < EXTRA_PLANES; ++slot)
        if (count > BASE_PLANES + slot && external(FM_READ(FM_Lv3dExtraLease[slot]))) --count;
    return count;
}

/* The planes are still ours: the all-external EVF set does not depend on the
 * graphics pool, a pool lease only on the pool generation it was taken in. */
static int lease_valid(void)
{
    return FM_READ(FM_Lv3dEvfAllExternal) || FM_READ(FM_Lv3dLeaseEpoch) == FM_XppGraphics_poolEpoch();
}

static unsigned int job_status(unsigned int overrun)
{
    if (!lease_valid()) return LEASE_LOST;
    if (FM_READ(requested_revision) != rendering->revision || !rec()) return REVISION_CHANGED;
    if (FM_READ(generation) != rendering->generation) return overrun;
    return DONE;
}

static unsigned int source_status(void)
{
    unsigned int status = job_status(SOURCE_CHANGED);
    if (status) return status;
    return FM_LiveSchedule_canCopy(&rendering->frame, FM_READ(stock_sequence), kernel_tick_count)
        ? DONE : SOURCE_CHANGED;
}

/* Only the worker task changes the all-external flag (maintain), so begin and
 * end of one store agree on it. Nonzero while a band store to an EVF external
 * plane (which shares DRAM with PLAY) is in flight. */
X70_SHARED volatile unsigned int FM_Lv3d_externalWriting;

int FM_Lv3dStoreBegin(void)
{
    if (FM_READ(FM_Lv3dEvfAllExternal)) {
        if (!rec()) return 0;
        __atomic_store_n(&FM_Lv3d_externalWriting, 1u, __ATOMIC_SEQ_CST);
        if (!rec()) {
            __atomic_store_n(&FM_Lv3d_externalWriting, 0u, __ATOMIC_RELEASE);
            return 0;
        }
        return 1;
    }
    return FM_XppGraphics_writeBegin(FM_READ(FM_Lv3dLeaseEpoch));
}

void FM_Lv3dStoreEnd(void)
{
    if (FM_READ(FM_Lv3dEvfAllExternal)) {
        __atomic_store_n(&FM_Lv3d_externalWriting, 0u, __ATOMIC_RELEASE);
        return;
    }
    FM_XppGraphics_writeEnd();
}

static struct StreamJob *oldest(unsigned int status)
{
    struct StreamJob *first = FM_READ(jobs[0].state) == status ? &jobs[0] : NULL;
    struct StreamJob *second = FM_READ(jobs[1].state) == status ? &jobs[1] : NULL;
    if (status != IDLE && first && second)
        return (int)(first->frame.sequence - second->frame.sequence) < 0 ? first : second;
    return first ? first : second;
}

static int jobs_idle(void)
{
    return FM_READ(jobs[0].state) == IDLE && FM_READ(jobs[1].state) == IDLE;
}

/* Seqlock: an odd counter means the record is being written. The reader
 * copies it and accepts the copy when the counter did not move. */
static void publish_latest(const struct FM_LiveStep *step, unsigned int tick)
{
    unsigned int seq = __atomic_load_n(&latest_seq, __ATOMIC_RELAXED);
    __atomic_store_n(&latest_seq, seq + 1, __ATOMIC_RELAXED);
    /* The odd counter must be visible before any field changes. */
    __atomic_thread_fence(__ATOMIC_RELEASE);
    latest_frame.frame = (struct FM_LiveJob){
        .source = step->complete, .sequence = schedule.sequence, .tick = tick,
        .plane = FM_LIVE_NO_PLANE, .ring_length = schedule.ring_length,
        .copy_ring = (unsigned char)FM_LiveSchedule_copyRing(&schedule),
    };
    latest_frame.generation = FM_READ(generation);
    __atomic_store_n(&latest_seq, seq + 2, __ATOMIC_RELEASE);
}

static int read_latest(struct LatestFrame *copy)
{
    for (unsigned int tries = 0; tries < 3; ++tries) {
        unsigned int seq = __atomic_load_n(&latest_seq, __ATOMIC_ACQUIRE);
        if (seq & 1u) continue;
        *copy = latest_frame;
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (__atomic_load_n(&latest_seq, __ATOMIC_RELAXED) == seq) return 1;
    }
    return 0;
}

static void count_late(unsigned int reason)
{
    __atomic_add_fetch(&FM_Lv3dLateReasons[reason - 1], 1, __ATOMIC_RELAXED);
    __atomic_add_fetch(&FM_Lv3dCounters.late, 1, __ATOMIC_RELAXED);
}

static void discard_ready(unsigned int reason)
{
    for (struct StreamJob *slot = jobs; slot != jobs + 2; ++slot) {
        if (FM_READ(slot->state) == READY) {
            FM_WRITE(slot->state, IDLE);
            count_late(reason);
        }
    }
}

/* Nonzero while the recipe editor is over the live picture. Its page needs more of the graphics pool the longer it is
 * open (glyph pages, icons), and a texture refused in a draw closes Focal: only the base planes stay for it. */
X70_SHARED volatile unsigned int FM_LiveView_basePlanes;

static unsigned int requested_planes(void)
{
    /* External planes are not the pool's: a Focal page cannot use them. */
    if (FM_READ(FM_Lv3dEvfAllExternal)) return FM_LIVE_MAX_PLANES;
    if (menu_open) return FM_LiveView_basePlanes ? BASE_PLANES : picker_planes;
    /* A held Q opens its editor in SETUP_REC, where no live-view frame comes
     * to drain a plane: only the base planes stay for it. The record names the
     * tick the page is due from, so this check (on each frame) times the hold. */
    const unsigned int due = FM_READ(xpp_gl_page_due_record);
    if (due && (int)(kernel_tick_count - due) >= 0 && kernel_tick_count - due < PAGE_DUE_TICKS)
        return BASE_PLANES;
#if FM_LV3D_STREAM
    unsigned int limit = FM_READ(FM_Lv3dLimitPlanes);
    if (limit == BASE_PLANES || limit == 5) return limit;
#endif
    return FM_LIVE_MAX_PLANES;
}

static void reserve_extra(unsigned int epoch)
{
    unsigned int count = FM_READ(FM_Lv3dPlaneCount);
    int evf_external = lease_evf && external_mapped();
    while (count < requested_planes()) {
        unsigned int slot = count - BASE_PLANES;
        void *block;
        if (evf_external && slot < EXTERNAL_PLANES) {
            /* The EVF takes its first two extra planes outside the pool, so
             * the LCD keeps the pool to itself. Retire their stale lines
             * once; the worker cleans each band it stores. */
            block = xpp_lv3d_evf_external_planes + slot * EVF_PLANE_BYTES;
            FM_Caches_transfer(block, EVF_PLANE_BYTES, FM_CACHES_INVALIDATE, FM_CACHES_NONE);
        } else {
            /* Reserve one plane at a time so an earlier hole can take a plane
             * before the allocator spends any of its largest free extent. */
            block = FM_XppGraphics_reserveWithHeadroom(plane_bytes(), CACHE_LINE, GRAPHICS_HEADROOM);
            if (!block || epoch != FM_XppGraphics_poolEpoch()) return;
        }
        FM_WRITE(FM_Lv3dExtraLease[slot], (unsigned int)block);
        FM_WRITE(FM_Lv3dPlaneCount, ++count);
    }
}

static int release_extra(unsigned int keep)
{
    unsigned int count = FM_READ(FM_Lv3dPlaneCount);
    if (count <= keep) return 1;
    for (struct StreamJob *slot = jobs; slot != jobs + 2; ++slot)
        if (FM_READ(slot->state) != IDLE && slot->frame.plane >= keep) return 0;
    if (!FM_LiveSchedule_planesDrained(&schedule, keep)) return 0;
    while (count > keep) {
        unsigned int *lease = &FM_Lv3dExtraLease[count - BASE_PLANES - 1];
        unsigned int address = __atomic_load_n(lease, __ATOMIC_ACQUIRE);
        /* An external plane was never the pool's: clear it, never release it. */
        if (address && !external(address) && FM_XppGraphics_releaseLease((void *)address)) break;
        __atomic_store_n(lease, 0, __ATOMIC_RELEASE);
        FM_WRITE(FM_Lv3dPlaneCount, --count);
    }
    /* A failure while the old planes were still live says nothing about
     * the space the next retry should find. Wake the renderer after sampling it. */
    picker_failures = FM_READ(xpp_gl_lease_failures_record);
    FM_XppGL_graphicsAvailable();
    return count == keep;
}

static void reserve_planes(void)
{
    unsigned int epoch = FM_XppGraphics_poolEpoch();
    lease_evf = stream_evf;
    if (lease_evf && all_external_allowed()) {
        /* The EVF runs on six planes outside the graphics pool, so Focal
         * pages keep the whole pool and the stream never yields to them.
         * Retire stale lines once; the worker cleans each band it stores. */
        for (unsigned int plane = 0; plane < FM_LIVE_MAX_PLANES; ++plane)
            FM_Caches_transfer((void *)external_plane(plane), EVF_PLANE_BYTES, FM_CACHES_INVALIDATE, FM_CACHES_NONE);
        FM_LiveSchedule_init(&schedule, BASE_PLANES);
        FM_WRITE(FM_Lv3dEvfAllExternal, 1);
        for (unsigned int slot = 0; slot < EXTRA_PLANES; ++slot)
            FM_WRITE(FM_Lv3dExtraLease[slot], external_plane(BASE_PLANES + slot));
        FM_WRITE(FM_Lv3dPlaneCount, FM_LIVE_MAX_PLANES);
        FM_Lv3dLeaseEpoch = epoch;
        FM_WRITE(FM_Lv3dLease, external_plane(0));
#if FM_LV3D_STREAM
        FM_WRITE(FM_Lv3dArm, 2);
#endif
        return;
    }
    void *block = FM_XppGraphics_reserveWithHeadroom(BASE_PLANES * plane_bytes(), CACHE_LINE,
                                                    menu_open ? 0 : GRAPHICS_HEADROOM);
    if (block && epoch == FM_XppGraphics_poolEpoch()) {
        FM_LiveSchedule_init(&schedule, BASE_PLANES);
        FM_WRITE(FM_Lv3dPlaneCount, BASE_PLANES);
        FM_Lv3dLeaseEpoch = epoch;
        FM_WRITE(FM_Lv3dLease, (unsigned int)block);
        reserve_extra(epoch);
    } else {
        count_late(LEASE_LOST);
    }
#if FM_LV3D_STREAM
    FM_WRITE(FM_Lv3dArm, FM_READ(FM_Lv3dLease) ? 2 : 3);
#endif
}

/* PLAY shows its own picture, so no plane is on the display any more, and no
 * live-view frame comes to drain the schedule. Forget the stream's frames and
 * give the pool its planes: the playback page needs the room. Back in REC the
 * stream starts as it does after a pool reset, with a new reservation. The
 * caller holds MAINTENANCE, so no frame runs beside this. */
static int forget_frames_and_extras(unsigned int planes)
{
    FM_WRITE(requested_revision, 0);
    __atomic_add_fetch(&generation, 1u, __ATOMIC_RELEASE);
    FM_Lv3dFront = 0;
    FM_LiveSchedule_init(&schedule, planes);
    for (unsigned int slot = EXTRA_PLANES; slot-- > 0;) {
        unsigned int plane = FM_READ(FM_Lv3dExtraLease[slot]);
        if (plane && !external(plane) && FM_XppGraphics_releasePage((void *)plane)) return 0;
        FM_WRITE(FM_Lv3dExtraLease[slot], 0);
        if (plane) FM_WRITE(FM_Lv3dPlaneCount, BASE_PLANES + slot);
    }
    return 1;
}

static void release_in_play(void)
{
    if (ui_mode != PLAY_MODE || FM_READ(FM_Lv3dEvfAllExternal) || !jobs_idle()) return;
    if (!forget_frames_and_extras(0) ||
        FM_XppGraphics_releasePage((void *)FM_READ(FM_Lv3dLease))) return;
    FM_WRITE(FM_Lv3dLease, 0);
    FM_WRITE(FM_Lv3dPlaneCount, 0);
    ++FM_Lv3dPlayReleases;
    FM_XppGL_graphicsAvailable();
}

/* The SET UP pages run in SETUP_REC. Stock shows its own buffer there and no
 * live-view frame comes, so the extra planes would stay until the menu is
 * left, and a Focal page short of memory could wait for them only in vain
 * (emulator, 2026-12-25: the Fn page lost its drawing, then the display
 * closed). The base planes stay: REC then needs no new large block. */
static int setup_holds_extras(void)
{
    return ui_mode == SETUP_REC_MODE && FM_READ(FM_Lv3dLease) && !FM_READ(FM_Lv3dEvfAllExternal) &&
           pool_planes() > BASE_PLANES && kernel_tick_count - schedule.stock_tick >= SETUP_RELEASE_TICKS;
}

static void release_in_setup(void)
{
    unsigned int expected = IDLE;
    if (!setup_holds_extras()) return;
    discard_ready(REVISION_CHANGED);
    if (!__atomic_compare_exchange_n(&state, &expected, MAINTENANCE, 0,
                                     __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    if (setup_holds_extras() && lease_valid() && jobs_idle() && forget_frames_and_extras(BASE_PLANES)) {
        ++FM_Lv3dSetupReleases;
        FM_XppGL_graphicsAvailable();
    }
    FM_WRITE(state, IDLE);
}

static void maintain(unsigned int command)
{
    unsigned int expected = IDLE;
    if (!__atomic_compare_exchange_n(&state, &expected, MAINTENANCE, 0,
                                     __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    unsigned int address = FM_READ(FM_Lv3dLease);
    unsigned int epoch = FM_XppGraphics_poolEpoch();
    if (address && !FM_READ(FM_Lv3dEvfAllExternal) && FM_READ(FM_Lv3dLeaseEpoch) != epoch) {
        FM_WRITE(FM_Lv3dLease, 0);
        for (unsigned int i = 0; i < EXTRA_PLANES; ++i)
            FM_WRITE(FM_Lv3dExtraLease[i], 0);
        FM_WRITE(FM_Lv3dPlaneCount, 0);
        FM_WRITE(FM_Lv3dEvfAllExternal, 0);
        address = 0;
    }
    if (command == RESERVE && !address && jobs_idle() && rec()
#if !FM_LV3D_STREAM
        && FM_READ(requested_revision)
#endif
    ) reserve_planes();
    if (command == RESERVE_EXTRA && address && FM_READ(requested_revision) && rec()) reserve_extra(epoch);
    if (command == RELEASE_EXTRA && address) release_extra(requested_planes());
    if (command == RELEASE_PLAY && address) release_in_play();
    if (command == RELEASE && address && jobs_idle() && !FM_READ(requested_revision) &&
        FM_LiveSchedule_drained(&schedule) &&
#if !FM_LV3D_STREAM
        !keep_lease() &&
#endif
        release_extra(BASE_PLANES) &&
        (FM_READ(FM_Lv3dEvfAllExternal) || FM_XppGraphics_releaseLease((void *)address) == 0)) {
        /* The all-external base planes were never the pool's. */
        FM_WRITE(FM_Lv3dLease, 0);
        FM_WRITE(FM_Lv3dEvfAllExternal, 0);
        FM_WRITE(FM_Lv3dPlaneCount, 0);
        FM_XppGL_graphicsAvailable();
    }
    FM_WRITE(state, IDLE);
}

static void notify(void);
static struct x70_timer clock_timer;
static int clock_held;
static unsigned int clock_tick;

__attribute__((used)) static void clock_check(void) { notify(); }
FM_ALIGNED_CALLBACK(FM_Lv3dClockCheck, clock_check);

/* With Pre-AF off, stock runs live view at a lower clock, too slow for the
 * LUT. Ask for the fastest one while there are frames to render, and drop the
 * request a second after the last, however the stream ended. Only the worker
 * calls these. The timer comes first: without it nothing would end the
 * request. */
static void hold_clock(void)
{
    clock_tick = kernel_tick_count;
    if (clock_held) return;
    if (!clock_timer.running &&
        x70_timer_start(&clock_timer, X70_TIMER_PERIODIC, CLOCK_CHECK_MS, FM_Lv3dClockCheck)) return;
    clock_held = !xpp_clock_request_level(CLOCK_CLIENT, CLOCK_FASTEST);
}

static void release_idle_clock(void)
{
    if (!clock_timer.running || kernel_tick_count - clock_tick < CLOCK_IDLE_TICKS) return;
    /* Also when the request reported an error: stock records the level before
     * it sets the divider, so the request may be gone. Forget it, so the next
     * frame asks again, and keep the timer to retry the release. */
    int failed = xpp_clock_request_level(CLOCK_CLIENT, CLOCK_NO_REQUEST);
    clock_held = 0;
    if (failed) return;
    (void)x70_timer_stop(&clock_timer);
}

static void task_entry(void *unused)
{
    (void)unused;
    int slow = 0;
    for (;;) {
        struct StreamJob *slot;
        /* The first job after a wait always starts, so a late wake-up cannot
         * stop the stream. */
        int queued = 0;
        while ((slot = oldest(POSTED))) {
            FM_WRITE(slot->state, WORKING);
            hold_clock();
            rendering = slot;
            /* A job waits behind the running one. Start it on the newest
             * complete frame while that frame is still inside the copy
             * window, and keep the slot's own generation and revision. */
            struct LatestFrame latest;
            if (read_latest(&latest) && latest.generation == slot->generation &&
                FM_LiveSchedule_rebind(&slot->frame, &latest.frame))
                __atomic_add_fetch(&FM_Lv3dRebinds, 1, __ATOMIC_RELAXED);
            if (queued && FM_LiveSchedule_startsLate(&slot->frame, kernel_tick_count, slow)) {
                ++FM_Lv3dLateStarts;
                FM_WRITE(slot->state, IDLE);
                continue;
            }
            queued = 1;
            FM_Lv3dSource = slot->frame.source;
            FM_Lv3dOutput = (unsigned int *)plane_address(slot->frame.plane);
            unsigned int mpidr;
            __asm__ volatile("mrc p15, 0, %0, c0, c0, 5" : "=r"(mpidr));
            FM_Lv3dTaskCore = mpidr & 0xffu;
            ++FM_Lv3dTaskRuns;
            unsigned int late = FM_Lv3dRenderJob(slot->frame.revision, slot->gray, lease_evf, pin, unpin,
                                                  source_status, job_status);
            if (!late) {
                ++FM_Lv3dCounters.rendered;
                slow = FM_Lv3dProfile.phase[FM_LV3D_JOB].last > SLOW_JOB_CYCLES;
                FM_WRITE(slot->state, READY);
            } else {
                count_late(late);
                FM_WRITE(slot->state, IDLE);
            }
        }
        unsigned int command = __atomic_exchange_n(&management, 0u, __ATOMIC_ACQ_REL);
        if (command) maintain(command);
        /* The clock check wakes this for a second after the last frame. */
        release_in_setup();
        if (FM_READ(neutral_request)) request_neutral(&neutral_request);
        release_idle_clock();
        /* A failed park ends the native entry; the provider keeps the task
         * parked so teardown deletes a dormant task. */
        if (!FM_Tasks_park(worker, 0)) {
            FM_Lv3dTaskError = -5;
            return;
        }
    }
}

static void notify(void)
{
    if (FM_READ(FM_Lv3dWorkerStarted)) {
        if (!FM_Tasks_wake(worker)) FM_Lv3dTaskError = -16;
    }
}

/* The playback page asks for this once PLAY's own picture is on the display.
 * Nonzero while the stream still holds pool memory: ask again later. */
static int request_play_release(void)
{
    if (ui_mode != PLAY_MODE || !FM_READ(FM_Lv3dLease) || FM_READ(FM_Lv3dEvfAllExternal) || !lease_valid()) return 0;
    for (struct StreamJob *slot = jobs; slot != jobs + 2; ++slot) {
        unsigned int ready = READY;
        (void)__atomic_compare_exchange_n(&slot->state, &ready, IDLE, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
    }
    FM_WRITE(management, RELEASE_PLAY);
    notify();
    return 1;
}

static void show(unsigned int *args, const struct FM_XppLiveViewFrame *desc, unsigned int address)
{
    output_descriptor = *desc;
    output_descriptor.address = address;
    args[1] = (unsigned int)&output_descriptor;
}

static void submit(struct StreamJob *slot, const struct FM_LiveJob *frame)
{
    slot->frame = *frame;
    slot->generation = FM_READ(generation);
    slot->revision = FM_READ(requested_revision);
    slot->gray = frame->revision && FM_XppLiveView_streamGray();
    ++FM_Lv3dCounters.submitted;
    FM_WRITE(slot->state, POSTED);
    notify();
}

static void stop_neutral(void)
{
    FM_WRITE(neutral_request, 0);
    if (suspend()) {
        restoring = 1;
        restore_queued = 0;
    }
}

static int picker_needs_lease(unsigned int menu, unsigned int tick, unsigned int address)
{
    if (!menu || FM_READ(FM_Lv3dEvfAllExternal)) {
        picker_order = PICKER_KEEP;
    } else if (picker_order == PICKER_KEEP) {
        unsigned int allocated = FM_READ(FM_Lv3dPlaneCount);
        unsigned int failures = FM_READ(xpp_gl_lease_failures_record);
        if (menu != ring_menu) {
            /* Reserve room for the first GPU draw as well as the scanout
             * lease. Waiting for the lease to fail misses draw-time pressure. */
            picker_planes = allocated > BASE_PLANES ? allocated : BASE_PLANES;
            if (picker_planes == FM_LIVE_MAX_PLANES) --picker_planes;
            picker_failures = failures;
            xpp_gl_artwork_wait_record = 0;
        }
        int waiting = FM_XppGL_waitingForGraphics();
        /* A page on the display can also lack room for one of its pictures
         * (the WB shift grid's colour plate, 512 KiB). The extra planes are
         * returned for it one by one; the base planes never are. */
        const int artwork = address && !waiting && xpp_gl_artwork_wait_record &&
            pool_planes() > BASE_PLANES;
        if (menu != ring_menu || (!waiting && !artwork) || allocated > picker_planes) picker_tick = tick;
        if (artwork && tick - picker_tick >= PICKER_RETRY_TICKS) {
            picker_planes = allocated - 1;
            picker_tick = tick;
        }
        if (address && waiting && failures != picker_failures && tick - picker_tick >= PICKER_RETRY_TICKS) {
            if (pool_planes() > BASE_PLANES) {
                /* Drop only as much as Focal needs. Retained leases can
                 * immediately go back to REC without another allocation.
                 * The external EVF planes are not the pool's to give: with
                 * only the base leases left, yield instead. */
                picker_planes = allocated - 1;
                picker_tick = tick;
            } else {
                picker_order = PICKER_YIELD;
            }
        }
    } else if (picker_order == PICKER_YIELD && !address && !FM_XppGL_waitingForGraphics()) {
        picker_order = PICKER_REORDERED;
    }
    return picker_order == PICKER_YIELD;
}

static void stream_step(unsigned int *args, unsigned int stock_address, int presented,
                        struct FM_XppLiveViewPaintRoute *paint)
{
    const struct FM_XppLiveViewFrame *desc = (const struct FM_XppLiveViewFrame *)args[1];
    unsigned int slot = stock_address - RING_START;
    /* Stock stages the first free buffer of its pool. Four are enough until
     * another client holds one, which can happen in any REC state; then the
     * next buffer joins the ring. Accept the whole pool and learn the
     * cadence from the stream. */
    const unsigned int slots = RING_SLOTS;
    unsigned int unit = args[0];
    unsigned int stock = ui_mode == REC_MODE && unit <= 1 &&
        slot < slots * RING_STRIDE && slot % RING_STRIDE == 0 &&
        display_descriptor(unit, desc) ? stock_address : 0;
    int display_changed = stock && unit != stream_evf;
    if (display_changed) stream_evf = unit;
    unsigned int menu = menu_open, tick = kernel_tick_count;
    unsigned int address = FM_READ(FM_Lv3dLease);
    int yield_picker = picker_needs_lease(menu, tick, address);
    /* A panel switch, or MF ASSIST turning to DIGITAL SPLIT IMAGE under the
     * all-external EVF set, drains and releases the lease; the next reserve
     * chooses again. */
    int resize = address && (stream_evf != lease_evf ||
        (FM_READ(FM_Lv3dEvfAllExternal) && input_settings[MF_ASSIST] == MF_ASSIST_SPLIT));
    unsigned int neutral = 0;
    unsigned int prior = FM_READ(requested_revision);
    unsigned int wanted = 0;
    if (ui_mode == REC_MODE && !stock)
        wanted = request(&neutral);
    if (!stock && wanted) {
        unsigned int reason = unit > 1 ? FM_LV3D_REJECT_UNIT :
            slot >= slots * RING_STRIDE ? FM_LV3D_REJECT_RANGE :
            slot % RING_STRIDE ? FM_LV3D_REJECT_ALIGNMENT : FM_LV3D_REJECT_DESCRIPTOR;
        FM_Lv3dRecordReject(reason, args[0], stock_address, desc);
    }
    unsigned int revision = stock && !resize && !presented && !restoring && !yield_picker && rec()
        ? request(&neutral) : 0;
    if (!revision) neutral = 0;
    if (address && !lease_valid()) {
        if (revision || prior || prior_neutral) stop_neutral();
        prior_neutral = 0;
        discard_ready(LEASE_LOST);
        FM_WRITE(requested_revision, 0);
        FM_Lv3dFront = 0;
        FM_LiveSchedule_init(&schedule, 0);
        FM_WRITE(management, RELEASE);
        notify();
        return;
    }
    if (!stock && unit == lease_evf && wanted && address && prior &&
        !presented && !restoring && !yield_picker && rec()) {
        /* Unknown source geometry breaks the worker's read window. The
         * private front and its last known descriptor are still valid. */
        __atomic_add_fetch(&generation, 1u, __ATOMIC_RELEASE);
        discard_ready(SOURCE_CHANGED);
        if (FM_LiveSchedule_holdRejected(&schedule)) {
            FM_Lv3dRingLength = 0;
            args[1] = (unsigned int)&output_descriptor;
            paint->target = FM_XppLiveViewPaint_SKIP;
            ++FM_Lv3dHeld;
            ++FM_Lv3dMisses;
            return;
        }
    }
    FM_WRITE(requested_revision, revision);
    if ((!revision && prior) || (!neutral && prior_neutral)) stop_neutral();
    prior_neutral = neutral;
    if (restoring && !restore_queued) restore_queued = restore(&restore_ticket);
    if (!address) {
        if (revision) {
            if (tick - reserve_tick >= RESERVE_RETRY_TICKS) {
                reserve_tick = tick;
                FM_WRITE(management, RESERVE);
                notify();
            }
            return;
        }
        if (!restoring) return;
    }

    if (display_changed) schedule.stock = 0;
    int changed = stock != schedule.stock;
    int mode_changed = display_changed || menu != ring_menu;
    if (!stock || revision != prior || mode_changed || tick - schedule.stock_tick > FM_LIVE_GAP_TICKS)
        __atomic_add_fetch(&generation, 1u, __ATOMIC_RELEASE);
    if (mode_changed) {
        FM_LiveSchedule_resetRing(&schedule);
        ring_menu = menu;
    }
    if (!stock || !revision || mode_changed || revision != prior)
        discard_ready(REVISION_CHANGED);
    struct StreamJob *ready = oldest(READY);
    if (ready && ready->generation != FM_READ(generation)) {
        discard_ready(SOURCE_CHANGED);
        ready = NULL;
    }
    const struct FM_LiveJob *result = changed && ready ? &ready->frame : NULL;
    struct StreamJob *free = oldest(IDLE);
    schedule.occupied = 0;
    for (struct StreamJob *slot = jobs; slot != jobs + 2; ++slot)
        if (!(result && slot == ready) && FM_READ(slot->state) != IDLE)
            schedule.occupied |= 1u << slot->frame.plane;
    unsigned int old_ring = schedule.ring_length;
    unsigned int allocated = FM_READ(FM_Lv3dPlaneCount);
    unsigned int wanted_planes = requested_planes();
    unsigned int enabled_planes = allocated < wanted_planes ? allocated : wanted_planes;
    schedule.count = enabled_planes >= 5 ? enabled_planes : BASE_PLANES;
    if (stock) ++FM_Lv3dCounters.frames;
    if (!revision) ++FM_Lv3dCounters.inactive;

    unsigned int published_tick = 0;
    unsigned int published = neutral ? publication(&published_tick) : 0;
    enum FM_LiveRestore exit = FM_LIVE_RESTORE_NONE;
    if (restoring) {
        exit = FM_LIVE_RESTORE_WAIT;
        if (restore_queued && native_published(restore_ticket, &published_tick))
            exit = FM_LIVE_RESTORE_PUBLISHED;
    }
    struct FM_LiveStep step = FM_LiveSchedule_step(&schedule, stock, tick, revision,
        neutral, published, published_tick, result, free != NULL, exit);
    if (old_ring && old_ring != schedule.ring_length)
        __atomic_add_fetch(&generation, 1u, __ATOMIC_RELEASE);
    FM_WRITE(stock_sequence, schedule.sequence);
    if (stock && changed && step.complete) publish_latest(&step, tick);
    FM_Lv3dRingLength = schedule.ring_length;
    if (exit && step.restored) {
        restoring = restore_queued = 0;
        FM_Lv3dRestoreTick = published_tick;
    }
    if (stock && changed) ++FM_Lv3dSubmitReasons[step.submit_reason];
    if (step.submit_reason == FM_LIVE_SUBMIT_NO_JOB_SLOT) ++FM_Lv3dCounters.busy;
    if (step.result == FM_LIVE_RESULT_DROPPED) count_late(DEADLINE_MISSED);

    if (revision && schedule.published && published_tick != FM_Lv3dPublicationTick) {
        FM_Lv3dPublicationTick = published_tick;
        FM_Lv3dFirstStreamTick = 0;
    }
    if (step.fresh) {
        FM_Lv3dFront = plane_address(step.front);
        FM_Lv3dShownSource = result->source;
        FM_Lv3dShownRevision = result->revision;
        if (result->revision && !FM_Lv3dFirstStreamTick) FM_Lv3dFirstStreamTick = tick;
        if (schedule.sequence - result->sequence == 2) ++FM_Lv3dAgeTwo;
        ++FM_Lv3dCounters.shown;
    }
    if (step.publish_neutral != FM_READ(neutral_request)) {
        FM_WRITE(neutral_request, step.publish_neutral);
        neutral_tick = tick;
        if (step.publish_neutral) notify();
    } else if (step.publish_neutral && tick - neutral_tick >= NEUTRAL_RETRY_TICKS) {
        /* One wake can find the recipe bank mid-update or the native refresh
         * refused. Nothing else wakes the worker while the base is pending. */
        neutral_tick = tick;
        notify();
    }
    if (result && step.result != FM_LIVE_RESULT_DEFERRED) FM_WRITE(ready->state, IDLE);
    if (step.job.plane != FM_LIVE_NO_PLANE) submit(free ? free : ready, &step.job);
    if (allocated > wanted_planes && FM_LiveSchedule_planesDrained(&schedule, wanted_planes)) {
        FM_WRITE(management, RELEASE_EXTRA);
        notify();
    } else if (allocated < wanted_planes && revision && tick - reserve_tick >= RESERVE_RETRY_TICKS) {
        reserve_tick = tick;
        FM_WRITE(management, RESERVE_EXTRA);
        notify();
    }

    /* Stock scans out its own frame during a panel switch. The old front
     * stays leased until the scheduler has drained the previous scanout. */
    if (resize || step.front == FM_LIVE_NO_PLANE) {
        FM_Lv3dFront = 0;
        if (revision) {
            paint->complete = step.complete;
            paint->target = FM_XppLiveViewPaint_SKIP;
        } else if (stock && address && jobs_idle() && FM_LiveSchedule_drained(&schedule)) {
#if !FM_LV3D_STREAM
            if (resize || !keep_lease()) {
                FM_WRITE(management, RELEASE);
                notify();
            }
#endif
        }
        return;
    }
    show(args, desc, FM_Lv3dFront);
    paint->complete = revision && step.fresh ? FM_Lv3dShownSource : 0;
    paint->target = !step.fresh ? FM_XppLiveViewPaint_SKIP
        : external(FM_Lv3dFront) ? FM_XppLiveViewPaint_CACHED : FM_XppLiveViewPaint_UNCACHED;
    if (!step.fresh) {
        ++FM_Lv3dHeld;
        if (revision) ++FM_Lv3dMisses;
    }
}

static void stream_handoff(unsigned int *args, unsigned int stock_address, int presented,
                           struct FM_XppLiveViewPaintRoute *paint)
{
    unsigned int expected = IDLE;
    if (!__atomic_compare_exchange_n(&state, &expected, HANDOFF, 0,
                                     __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        __atomic_add_fetch(&FM_Lv3dHandoffBusy, 1, __ATOMIC_RELAXED);
        /* The worker is reserving or releasing planes. The stock frame is
         * still the neutral base, so show the private front once more.
         * Maintenance never releases the front plane: it frees extras only
         * above the front and the base lease only without a front. */
        if (FM_Lv3dFront && !presented && ui_mode == REC_MODE && args[0] == lease_evf &&
            lease_valid()) {
            args[1] = (unsigned int)&output_descriptor;
            paint->target = FM_XppLiveViewPaint_SKIP;
            ++FM_Lv3dHeld;
            ++FM_Lv3dMisses;
        }
        return;
    }
    stream_step(args, stock_address, presented, paint);
    FM_WRITE(state, IDLE);
}

__attribute__((used)) static void start_worker(void)
{
    /* Two tasks on different cores can ask for the first start at once. One
     * claims it: two workers on worker_stack crash the core they run on. */
    if (__atomic_exchange_n(&worker_claimed, 1, __ATOMIC_ACQ_REL)) return;
    /* Core 1: stock draws the display from higher-priority tasks pinned to
     * core 0, and a redraw there held a core-0 worker for whole frames. */
    const struct FM_TaskConfig configuration = {
        .channel = 0, .priority = 11, .stack_bytes = sizeof worker_stack,
        .entry = FM_Lv3dTaskEntry, .context = NULL, .stack = worker_stack,
        .name = "FM_LV3D", .cores = 2,
    };
    if (FM_Tasks_start(&configuration, &worker)) {
        FM_Lv3dTaskError = 0;
        FM_WRITE(FM_Lv3dWorkerStarted, 1);
    } else {
        FM_Lv3dTaskError = -22;
        FM_WRITE(worker_claimed, 0);
    }
#if FM_LV3D_STREAM
    if (!FM_READ(FM_Lv3dWorkerStarted)) {
        FM_WRITE(FM_Lv3dArm, 5);
        return;
    }
    for (unsigned int i = 0; i < NODES; ++i) {
        test_nodes[1][i] = LUT3D_RGB_NODE((128 + 37) * 4, (128 - 13) * 8, (128 + 9) * 8);
        test_nodes[0][i] = LUT3D_RGB_NODE((128 - 22) * 4, (128 + 14) * 8, (128 - 7) * 8);
    }
    FM_WRITE(management, RESERVE);
    notify();
#endif
}
FM_ALIGNED_CALLBACK(FM_Lv3dStartWorker, start_worker);

#if FM_LV3D_STREAM
__attribute__((used)) static void poll(void)
{
    if (FM_READ(FM_Lv3dArm) == 1 && rec() && FM_READ(FM_Lv3dCore0))
        (void)x70_menu_post(FM_Lv3dStartWorker);
}
FM_ALIGNED_CALLBACK(FM_Lv3dPoll, poll);
#endif

static void stream_start(void)
{
#if FM_LV3D_STREAM
    (void)x70_timer_start(&poll_timer, X70_TIMER_PERIODIC, 100, FM_Lv3dPoll);
#else
    if (!FM_READ(FM_Lv3dWorkerStarted)) start_worker();
#endif
}

void (*const FM_Lv3dStart)(void) = stream_start;
void (*const FM_Lv3dRunTask)(void *) = task_entry;
int (*const FM_Lv3dPlayRelease)(void) = request_play_release;
void (*const FM_Lv3dHandoff)(unsigned int *, unsigned int, int,
                             struct FM_XppLiveViewPaintRoute *) = stream_handoff;
