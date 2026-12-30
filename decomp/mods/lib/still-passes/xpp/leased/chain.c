/* lib/still-passes/xpp: the still-pass chain on the X-Processor Pro (include/xpp_still.h).
 *
 * Seam: a word hook on the still JPEG request's begin-handler slot, the target symbol
 * xpp_still_begin_slot (X-T20 2.11: 0x292d47c, in segment 7's delivered image; stock
 * metadata_begin_compression is the word it holds). The hook is an ordinary AAPCS C function
 * called as stock calls the slot: event + 0x14 -> state, state + 0x20 -> request (read from
 * metadata_begin_compression's body). Stock begin runs once per request (retries re-submit
 * without it), so each plane is processed once. X-T20 capture can apply the passes upstream of
 * the stock preview/thumbnail resize and hand the already processed plane to this handler.
 *
 * Outside REC the begin handler calls stock with the same event. The X-T20
 * RAW converter runs the chain before stock resizes its developed plane.
 */
#if defined(__arm__) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif
#include "x70mod.h"
#include "../include/xpp_still.h"
#include "../include/xpp_still_offer.h"
#include "../include/xpp_still_arena.h"
#include "../include/xpp_still_memory.h"
#include "../include/xpp_still_resize.h"
#include "../include/xpp_still_conversion.h"
#include "../include/xpp_shuffle.h"
#include "../include/fm_still_queries.h"
#include "fm_caches.h"
#include "fm_look_order.h"
#include "fm_picture_effects.h"
#ifdef XPP_STILL_FUSED
#include "../include/fm_still_fused.h"
#endif



struct xpp_async_event;     /* begin's argument: event + 0x14 -> state; state + 0x20 -> request */
extern void metadata_begin_compression(struct xpp_async_event *event);
extern const char xpp_still_begin_slot[];
extern unsigned int *volatile xpp_l1_table_ptr;          /* the kernel's first-level table base word */
extern volatile unsigned char ui_mode;                   /* the live UI mode (REC 3, PLAY 4, ...) */
#ifdef XPP_STILL_TRACE
extern void *volatile tx_current_threads[];              /* per-core current ThreadX TCB pointers */
#endif
#if defined(XPP_STILL_DRIVE_CONTINUOUS) || defined(XPP_STILL_AE_BRACKET)
extern const volatile unsigned char input_settings[];     /* the live UI/REC input state (read only) */
#endif
/* The kernel's delay/tick calls are target symbols: dispatch_delay_request
 * (0 = yield, else dly_tsk, ms) and dispatch_elapsed_milliseconds (ticks x 10). */
extern int dispatch_delay_request(unsigned int milliseconds);
extern unsigned int dispatch_elapsed_milliseconds(unsigned int since);

volatile unsigned int xpp_still_plane_order = XPP_PLANE_ORDER;
volatile unsigned int xpp_still_begins, xpp_still_mains, xpp_still_refused, xpp_still_ran, xpp_still_permuted,
    xpp_still_walks, xpp_still_burst;
const unsigned int xpp_still_min_width = XPP_STILL_MIN_WIDTH;
unsigned char *xpp_effect_arena;
volatile unsigned int xpp_still_arena_bytes = XPP_EFFECT_ARENA_BYTES;
volatile unsigned int xpp_still_arena_last, xpp_still_arena_failed, xpp_still_yields, xpp_still_max_slice,
    xpp_still_aborted;
#ifdef XPP_STILL_AE_BRACKET
volatile unsigned int xpp_still_peer_yields, xpp_still_bracket_busy;
/* Only the worker that owns the `running` gate may update this. */
static int bracket_active;
#endif
#ifdef XPP_STILL_PROCESSING_RECORD
X70_SHARED volatile unsigned int FM_XppStill_processing;
#endif
#ifdef XPP_STILL_TRACE
struct xpp_still_trace xpp_still_trace;
volatile unsigned int xpp_still_trace_count;
#endif

/* Rows per strip of a walk: 16 rows of an L plane are 192 KB, so a strip and the rows the lagging stages
 * still hold stay in L2 between stages. */
#define PASSES FM_XPP_STILL_MEMORY_PASSES

/* Every MiB of [address, address + bytes) must be a valid section or supersection in the kernel's live
 * first-level table with VA == PA, privileged read/write (APX 0, AP 1 or 3), Normal memory (TEX 1xx,
 * TEX 001 C=0 B=0, or TEX 000 C=1) and bits 8..5 zero (domain 0 / supersection PA[39:36]). */
int xpp_still_mapped_rw(unsigned int address, unsigned int bytes)
{
    const unsigned int *l1 = xpp_l1_table_ptr;
    unsigned int mb, last = (address + bytes - 1u) >> 20;
    if (!bytes || ((unsigned int)l1 & 0x3fffu) || (unsigned int)l1 < 0x00040000u || (unsigned int)l1 >= 0x02c00000u)
        return -14;
    for (mb = address >> 20; mb <= last; ++mb) {
        unsigned int d = l1[mb], tex = (d >> 12) & 7u, cb = (d >> 2) & 3u, pa;
        if ((d & 2u) == 0)
            return -14;
        pa = (d & (1u << 18)) ? ((d & 0xff000000u) | (mb << 20 & 0x00f00000u)) : (d & 0xfff00000u);
        if (pa != mb << 20 || (d & (1u << 15)) || ((d >> 10) & 3u) == 0 || (d & 0x1e0u))
            return -14;
        if (!((tex & 4u) || (tex == 1u && cb == 0u) || (tex == 0u && (cb & 2u))))
            return -14;
    }
    return 0;
}

#ifndef XPP_STILL_SOURCE_WINDOWS
static int in_window(unsigned int source, unsigned int lo, unsigned int hi, unsigned int stride, unsigned int rows)
{
    return source >= lo && source < hi && (hi - source) / stride >= rows;
}
#endif

#include "../include/xpp_still_windows.h"

static int plane_of(const unsigned int *channel, unsigned int converting_raw, unsigned int small,
                    struct xpp_still_plane *out)
{
    unsigned int pitch = channel[0], x = channel[1], y = channel[2];
    unsigned int width = channel[3], height = channel[4], source = channel[5];
    int second_bracket_plane = 0;
#ifdef XPP_STILL_BRACKET_SECOND_SOURCE
    /* The native second L 3:2 bracket buffer still requires a live mapping. */
    second_bracket_plane = XPP_STILL_AE_BRACKET() && source == XPP_STILL_BRACKET_SECOND_SOURCE &&
                           pitch == 6000u && width == pitch && height == 4000u && !x && !y;
#endif
    if (!source || (source & 3) || !width || (width & 1) || (x & 1) || width > XPP_STILL_MAX_WIDTH || !height ||
        height > XPP_STILL_MAX_HEIGHT || pitch < x + width || pitch > XPP_STILL_MAX_PITCH ||
        y > XPP_STILL_MAX_HEIGHT ||
        (!converting_raw && !small && !second_bracket_plane &&
#ifdef XPP_STILL_SOURCE_WINDOWS
         !xpp_still_in_windows(source, pitch * 2, y + height)) ||
#else
         !(in_window(source, XPP_STILL_BANK1_LO, XPP_STILL_BANK1_HI, pitch * 2, y + height) ||
           in_window(source, XPP_STILL_BANK0_LO, XPP_STILL_BANK0_HI, pitch * 2, y + height))) ||
#endif
        xpp_still_mapped_rw(source, pitch * 2 * (y + height)))
        return -22;
    out->stride = pitch * 2;
    out->base = (unsigned char *)source + y * out->stride + x * 2;
    out->width = width;
    out->height = height;
    out->order = xpp_still_plane_order;
    out->converting_raw = converting_raw;
    return 0;
}

int xpp_still_plane_of(const unsigned char *request, struct xpp_still_plane *out)
{
    return plane_of((const unsigned int *)(request + 0xa0), 0, 0, out);
}

static void crop_plane(struct xpp_still_plane *plane, unsigned int x, unsigned int y)
{
    FM_StillRect crop;
    if (!FM_XppStillSavedWindow(x, y, plane->width, plane->height, &crop))
        return;
    if (!crop.width || !crop.height || ((crop.x | crop.width) & 1u) ||
        crop.x >= plane->width || crop.y >= plane->height ||
        crop.width > plane->width - crop.x || crop.height > plane->height - crop.y)
        return;
    plane->base += crop.y * plane->stride + crop.x * 2u;
    plane->width = crop.width;
    plane->height = crop.height;
}

#include "../include/xpp_still_registry.h"

static void maintain(const struct xpp_still_plane *plane, unsigned int first, unsigned int end, int invalidate)
{
    unsigned char *rows = plane->base + first * plane->stride;
    unsigned int bytes;
    if (first >= end)
        return;
    bytes = (end - first - 1) * plane->stride + plane->width * 2;
    /* The stock plane's rows. */
    if (invalidate)
        FM_Caches_transferEnclosing(rows, bytes, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_MAY_WALK);
    else
        FM_Caches_transferEnclosing(rows, bytes, FM_CACHES_CLEAN, FM_CACHES_MAY_WALK);
}

/* ---- Stretches (xpp_still.h "Time"). ---- */
static unsigned int stretch_since, window_source, window_bytes;
/* The held arena, checked with the window: stock can remap either range while a stretch sleeps. */
static unsigned int arena_source, arena_bytes;

static void stretch_begin(void)
{
    stretch_since = dispatch_elapsed_milliseconds(0);
}

/* The end of a stretch: its length into xpp_still_max_slice. */
static void stretch_measure(void)
{
    unsigned int spent = dispatch_elapsed_milliseconds(0) - stretch_since;
    if (spent > xpp_still_max_slice)
        xpp_still_max_slice = spent;
}

/* Before a stage call or a settle: past XPP_STILL_SLICE_MS, sleep so the tasks below comp run, then make sure the window and the
 * held arena are still mapped as Normal read/write memory. Nonzero = stop the run (a range went away or was remapped while comp
 * slept). */
static int stretch_check(void)
{
    if (dispatch_elapsed_milliseconds(0) - stretch_since >= XPP_STILL_SLICE_MS) {
        stretch_measure();
        ++xpp_still_yields;
        (void)dispatch_delay_request(XPP_STILL_REST_MS);
        stretch_begin();
#ifdef XPP_STILL_AE_BRACKET
    } else if (bracket_active) {
        ++xpp_still_peer_yields;
        (void)dispatch_delay_request(0);
#endif
    } else {
        return 0;
    }
    if (xpp_still_mapped_rw(window_source, window_bytes) != 0)
        return 1;
    return arena_bytes && xpp_still_mapped_rw(arena_source, arena_bytes) != 0;
}

/* Keep the existing telemetry assignments and give Smooth Skin bit 9. */
static unsigned int published(unsigned int ran)
{
    static const FM_XppStillBit bits[] = {
        {FM_LOOK_FILM_TABLE, 10},
        {FM_LOOK_COLOR, 0},
        {FM_LOOK_TONE, 1},
        {FM_LOOK_SMOOTH, 9},
        {FM_LOOK_TEXTURE, 3},
        {FM_LOOK_LOCAL_CONTRAST, 2},
        {FM_LOOK_LIGHT, 4},
        {FM_LOOK_DIFFUSION, 8},
        {FM_LOOK_LEAK, 5},
        {FM_LOOK_BORDER, 6},
        {FM_LOOK_STAMP, 7},
    };
    return still_bits(bits, sizeof bits / sizeof *bits, ran);
}
/* What a pass draws on this photo, NULL for nothing. The effects over a finished photo are left off the shots of a series,
 * and a combined photo, `photo`, gets only those. */
static const void *settings_of(const FM_StillFeature *feature, const FM_StillShot *shot,
                               const struct FM_PictureEffectsFinish *photo)
{
    if (photo)
        return feature->combined ? feature->combined(photo) : NULL;
    if (feature->combined && shot->origin == FM_STILL_CAPTURE && FM_PictureEffects_inSeries())
        return NULL;
    return feature->latch(shot);
}

/* Latch every pass before any is asked. A pass without settings leaves this picture alone. */
static unsigned int wanted(const FM_StillShot *shot, unsigned int *arena, const void *settings[PASSES],
                           const struct FM_PictureEffectsFinish *photo)
{
    unsigned int k, mask = 0;
    *arena = 0;
    for (k = 0; k < PASSES; ++k) {
        const FM_StillFeature *feature = passes[k];
        if (!feature || !FM_StillVisible(feature))
            continue;
        settings[k] = settings_of(feature, shot, photo);
        if (!settings[k])
            continue;
        mask |= 1u << k;
        if (FM_XppStillStorage(feature) & XPP_STILL_ARENA)
            *arena = 1;
    }
    return mask;
}

unsigned int FM_XppStill_workspaceBytes(void)
{
    unsigned int active = 0, arena = 0;
    struct FM_XppStillMemory memory;
    for (unsigned int k = 0; k < PASSES; ++k) {
        const FM_StillFeature *feature = passes[k];
        if (!feature || !FM_StillVisible(feature) || (feature->wanted && !feature->wanted()))
            continue;
        active |= 1u << k;
        arena |= FM_XppStillStorage(feature) & XPP_STILL_ARENA;
    }
    if (FM_XppStillMemory_layout(passes, PASSES, active, arena ? FM_XppStillArena_plan.scratch : 0, &memory))
        return 0;
    return memory.bytes;
}

#ifdef XPP_STILL_TRACE
/* A sample of the plane in its own byte order, for the graph board's byte-order check: eight rows
 * spread over the window, the first XPP_STILL_TRACE_PIXELS pairs of each. Only a run that takes a
 * pass records it (with every pass off the chain does not read the plane). */
static void trace_plane(const struct xpp_still_plane *plane, const unsigned int *channel,
                        unsigned int channel_words)
{
    unsigned int r, k, pairs = plane->width / 2, rows;
    struct xpp_still_trace *t = &xpp_still_trace;
    for (k = 0; k < 8; ++k)
        t->channel[k] = k < channel_words ? channel[k] : 0;
    t->pitch = channel[0];
    t->x = channel[1];
    t->y = channel[2];
    t->width = channel[3];
    t->height = channel[4];
    t->source = channel[5];
    t->bank = channel[5] >= XPP_STILL_BANK1_LO && channel[5] < XPP_STILL_BANK1_HI ? 1u : 0u;
    t->mapped = t->refused = 0;
    t->mapped = xpp_still_mapped_rw(channel[5], channel[0] * 2u * (channel[2] + channel[4])) == 0;
    t->order = xpp_still_plane_order;
    rows = plane->height < XPP_STILL_TRACE_ROWS ? plane->height : XPP_STILL_TRACE_ROWS;
    for (r = 0; r < rows; ++r) {
        unsigned int at = plane->height > XPP_STILL_TRACE_ROWS ? r * (plane->height / XPP_STILL_TRACE_ROWS) : r;
        const unsigned int *w = (const unsigned int *)(plane->base + at * plane->stride);
        unsigned int n = pairs < XPP_STILL_TRACE_PIXELS ? pairs : XPP_STILL_TRACE_PIXELS;
        for (k = 0; k < n; ++k)
            t->sample[r * XPP_STILL_TRACE_PIXELS + k] = w[k];
    }
    t->sample_rows = rows;
    t->sample_pixels = pairs < XPP_STILL_TRACE_PIXELS ? pairs : XPP_STILL_TRACE_PIXELS;
    ++xpp_still_trace_count;
}
#endif

#ifdef XPP_STILL_FUSED
/* The latest run's cost, and the checks' switch to the separate walks. */
FM_StillXppFusedCost FM_XppStill_cost;
volatile unsigned int FM_XppStill_separateWalks, FM_XppStill_fusedRuns, FM_XppStill_fusedRefused;
static FM_StillXppFusedPass fused[PASSES];

/* Bytes to add to the reservation for one combined run, or 0 for separate walks. One pass
 * with one stage has nothing to share. */
static unsigned int fused_scratch(unsigned int ran, const void *const settings[PASSES])
{
    unsigned int stages = 0;
    for (unsigned int k = 0; k < PASSES; ++k)
        if (ran >> k & 1u)
            stages += passes[k]->pass->stage_count;
    if (FM_XppStill_separateWalks || stages < 2)
        return 0;
    for (unsigned int k = 0; k < PASSES; ++k)
        fused[k] = (FM_StillXppFusedPass){
            .pass = passes[k] ? passes[k]->pass : 0, .settings = settings[k], .wanted = ran >> k & 1u,
        };
    return FM_StillXppFusedScratch(fused, PASSES);
}
#endif

/* `converting_raw`: in playback, whose photo and work memory are not the capture's. */
static __attribute__((noinline)) int run_passes(const unsigned char *request, const unsigned int channel[6],
                      unsigned int converting_raw, const unsigned char *capture_record, bool small,
                      const struct FM_PictureEffectsFinish *photo)
{
    struct xpp_still_plane plane;
    unsigned int k, ran, bound = 0, taking = 0, walks = 0, burst = 0, arena;
    unsigned char *held = 0;
    struct FM_XppStillMemory memory;
    int stopped = 0;
    const void *settings[PASSES] = {0};
    xpp_still_permuted = 0;
    xpp_still_yields = 0;
#ifdef XPP_STILL_DRIVE_CONTINUOUS
    burst = !converting_raw && XPP_STILL_DRIVE_CONTINUOUS() ? 1u : 0u;
#endif
    xpp_still_burst = burst;
    /* Every pass off: the plane, the page table and the heap are never touched. */
    const FM_XppStillSource source = {
        .origin = converting_raw && !photo ? FM_STILL_RAW_CONVERSION : FM_STILL_CAPTURE,
        .request = request, .channel = request ? channel : NULL, .capture_record = capture_record,
    };
    const FM_StillShot shot = {
        .origin = source.origin, .output = FM_STILL_JPEG,
        .drive = burst ? FM_STILL_CONTINUOUS : FM_STILL_SINGLE, .small = small, .source = &source,
    };
    ran = wanted(&shot, &arena, settings, photo);
    xpp_still_ran = published(ran);
    xpp_still_walks = 0;
    if (!ran)
        return 0;
    if (plane_of(channel, converting_raw, small, &plane)) {
        ++xpp_still_refused;
        xpp_still_ran = 0;
#ifdef XPP_STILL_TRACE
        if (!converting_raw && !small) {
            xpp_still_trace.refused = 1;
            xpp_still_trace.plane_error = 22;
        }
#endif
        return -1;
    }
#ifdef XPP_STILL_TRACE
    if (!converting_raw && !small)
        trace_plane(&plane, channel, request ? 8 : 6);
#endif
    if (request)
        crop_plane(&plane, channel[1], channel[2]);
#ifdef XPP_STILL_PROCESSING_RECORD
    if (!converting_raw)
        FM_XppStill_processing = 1;
#endif
    window_source = channel[5];
    window_bytes = channel[0] * 2u * (channel[2] + channel[4]);
    int refused = FM_XppStillMemory_layout(passes, PASSES, ran, arena ? FM_XppStillArena_plan.scratch : 0, &memory);
#ifdef XPP_STILL_FUSED
    /* The combined run keeps the passes' slots apart, behind the memory the separate walks share.
     * RAW CONVERSION's uncached lease stays small and keeps the separate walks, as does a plane in
     * another byte order: the combined run does not repack. */
    unsigned int fused_at = (memory.bytes + 63u) & ~63u;
    unsigned int fused_bytes = refused || converting_raw || burst || plane.order != XPP_ORDER_Y0Y1CBCR ?
                               0 : fused_scratch(ran, settings);
    if (fused_bytes && fused_at + fused_bytes <= XPP_STILL_CACHED_ARENA_BYTES)
        memory.bytes = fused_at + fused_bytes;
    else if (fused_bytes) {
        fused_bytes = 0;
        ++FM_XppStill_fusedRefused;
    }
#endif
    if (refused) {
        ++xpp_still_arena_failed;
    } else if (memory.bytes) {
        xpp_still_arena_bytes = memory.bytes;
        held = FM_XppStillArena_reserve(memory.bytes, converting_raw);
        /* The reservation's live mapping, not only the plane: a range stock has remapped or unmapped is not ours to write. */
        if (held && xpp_still_mapped_rw((unsigned int)held, memory.bytes)) {
            FM_XppStillArena_release(held, converting_raw);
            held = 0;
        }
        if (held) {
            xpp_effect_arena = held;
            xpp_still_arena_last = (unsigned int)xpp_effect_arena;
            arena_source = (unsigned int)held;
            arena_bytes = memory.bytes;
            bound = ran;
            FM_XppStillMemory_bind(passes, PASSES, bound, &memory, held);
        } else {
            ++xpp_still_arena_failed;
        }
    }
    stretch_begin();
#ifdef XPP_STILL_AE_BRACKET
    bracket_active = !converting_raw && XPP_STILL_AE_BRACKET();
#endif
    FM_StillXppStock stock = {
        .plane = &plane, .arena = held, .arena_bytes = arena ? XPP_EFFECT_ARENA_BYTES : 0,
#ifdef XPP_STILL_AE_BRACKET
        .strip_rows = bracket_active ? 4u : 0u,
#endif
        .check_slice = stretch_check, .maintain = maintain,
    };
#ifdef XPP_STILL_FUSED
    if (held && fused_bytes) {
        FM_StillResult result = FM_StillXppRunFused(&stock, fused, PASSES, held + fused_at, &shot,
                                                   &taking, &FM_XppStill_cost);
        ++FM_XppStill_fusedRuns;
        walks = FM_XppStill_cost.traversals;
        stopped = result == FM_STILL_WITHHELD;
        /* Changed rows of a stopped run can still be in the cache. Maintenance by address faults on a
         * plane that stock has unmapped. */
        if (stopped && taking && !xpp_still_mapped_rw(window_source, window_bytes))
            maintain(&plane, 0, plane.height, 0);
        ran = 0;    /* no separate walk */
    }
#endif
    for (k = 0; k < PASSES; ++k) {
        const FM_StillFeature *pass = passes[k];
        if (!(ran >> k & 1u) ||
            (!held && ((FM_XppStillStorage(pass) & XPP_STILL_ARENA) || pass->table_bytes)))
            continue;
        FM_StillResult result = FM_StillXppRunStock(&stock, &portable_entries[k], settings[k],
                                                   &shot, true, &walks, &xpp_still_permuted);
        if (result == FM_STILL_APPLIED)
            taking |= 1u << k;
        if (result == FM_STILL_WITHHELD) {
            stopped = 1;
            break;
        }
    }
    stretch_measure();
#ifdef XPP_STILL_AE_BRACKET
    bracket_active = 0;
#endif
    if (held)
        FM_XppStillMemory_bind(passes, PASSES, bound, &memory, 0);
    xpp_effect_arena = 0;
    arena_source = arena_bytes = 0;
    if (held)
        FM_XppStillArena_release(held, converting_raw);
#ifdef XPP_STILL_PROCESSING_RECORD
    if (!converting_raw)
        FM_XppStill_processing = 0;
#endif
    if (stopped)
        ++xpp_still_aborted;
    xpp_still_walks = walks;
    /* A stopped run can mean that stock took the preview back: nothing may be derived from it. */
    return stopped && (small || photo) ? -1 : (int)taking;
}

#if defined(XPP_STILL_SHARED_RESIZE) || defined(XPP_STILL_RAW_CONVERSION)
/* The capture, JPEG and conversion workers share pass stages and workspaces. */
static volatile unsigned int running;
#endif

#ifdef XPP_STILL_RAW_CONVERSION
static unsigned int conversion_values;

unsigned int FM_XppStill_conversionValue(enum FM_RawField field)
{
    return FM_Xt20Raw_field(conversion_values, field);
}

/* Whether a conversion with these values runs any pass (1 also while another run holds the chain). */
int FM_XppStill_conversionWanted(unsigned int job)
{
    const void *settings[PASSES] = {0};
    unsigned int arena;
    if (!__sync_bool_compare_and_swap(&running, 0, 1))
        return 1;
    conversion_values = job;
    const FM_XppStillSource source = {.origin = FM_STILL_RAW_CONVERSION};
    const FM_StillShot shot = {.origin = FM_STILL_RAW_CONVERSION, .output = FM_STILL_JPEG, .source = &source};
    const unsigned int mask = wanted(&shot, &arena, settings, 0);
    conversion_values = 0;
    __sync_lock_release(&running);
    return mask != 0;
}

void FM_XppStill_runConversion(unsigned int source, unsigned int width, unsigned int height, unsigned int job)
{
    const unsigned int channel[] = {width, 0, 0, width, height, source};
    if (!__sync_bool_compare_and_swap(&running, 0, 1))
        return;
    conversion_values = job;
    run_passes(0, channel, 1, 0, false, 0);
    conversion_values = 0;
    __sync_lock_release(&running);
}
#endif

/* The effects a series was taken without, over the photo combined from it. */
static void finish(const struct FM_PictureEffectsFinish *photo)
{
    const unsigned int channel[] = {photo->pitch / 2u, 0, 0, photo->width, photo->height, (unsigned int)photo->pixels};
    if (!__sync_bool_compare_and_swap(&running, 0, 1)) {
        *photo->failed = 1;
        return;
    }
    if (run_passes(0, channel, 1, 0, false, photo) < 0) /* an effect without its work memory is left off */
        *photo->failed = 1;
    __sync_lock_release(&running);
}
FM_ON(FM_PictureEffectsFinish, finish);

static const unsigned char *rec_request;

const unsigned char *FM_XppStill_recRequest(void)
{
    return rec_request;
}

/* RANDOM EFFECTS (xpp_shuffle.h): its drawn look is latched for this run before any pass is asked, and dropped after. */
static unsigned int run(const unsigned char *request, const unsigned int channel[6],
                        const unsigned char *capture_record)
{
    int taking;
    unsigned int burst = 0;
#if defined(XPP_STILL_SHARED_RESIZE) || defined(XPP_STILL_RAW_CONVERSION)
    if (!__sync_bool_compare_and_swap(&running, 0, 1)) {
#ifdef XPP_STILL_AE_BRACKET
        if (XPP_STILL_AE_BRACKET())
            __atomic_fetch_add(&xpp_still_bracket_busy, 1u, __ATOMIC_RELAXED);
#endif
        return 0;
    }
#endif
#ifdef XPP_STILL_DRIVE_CONTINUOUS
    burst = (XPP_STILL_DRIVE_CONTINUOUS()) ? 1u : 0u;
#endif
    FM_XppStillRunStarting_emit(&(struct FM_XppStillRunStarting){.burst = burst != 0});
    rec_request = request;
    taking = run_passes(request, channel, 0, capture_record, false, 0);
    rec_request = 0;
    FM_XppStillRunFinished_emit();
#if defined(XPP_STILL_SHARED_RESIZE) || defined(XPP_STILL_RAW_CONVERSION)
    __sync_lock_release(&running);
#endif
    return taking < 0 ? 0 : (unsigned int)taking | FM_XPP_STILL_RESIZE_OWNED;
}

#ifdef XPP_STILL_SQUARE_SIZES
static const unsigned short squares[] = {XPP_STILL_SQUARE_SIZES};
#endif

/* A main still: at least xpp_still_min_width wide, or an exact square of
 * a primary request. The thumbnail, preview and RAF preview are smaller. */
static int main_window(unsigned int width, unsigned int height, int primary)
{
    if (width >= xpp_still_min_width)
        return 1;
#ifdef XPP_STILL_SQUARE_SIZES
    if (primary && width == height)
        for (unsigned int k = 0; k < sizeof squares / sizeof *squares; ++k)
            if (width == squares[k])
                return 1;
#else
    (void)height;
    (void)primary;
#endif
    return 0;
}

#ifdef XPP_STILL_SHARED_RESIZE
unsigned int FM_XppStill_runResize(const unsigned int channel[6], const unsigned char *shot)
{
    FM_StillRect crop;
    if (!main_window(channel[3], channel[4], 1) ||
        FM_XppStillSavedWindow(0, 0, channel[3], channel[4], &crop))
        return 0;
    return run(0, channel, shot);
}
#endif

/* What to tell whoever watches the shots. */
static void still_reached(const unsigned char *request)
{
    struct xpp_still_plane plane;
    struct FM_StillReached reached = {.request = request};
    if (xpp_still_plane_of(request, &plane) == 0) {
        reached.pixels = plane.base;
        reached.width = plane.width;
        reached.stride = plane.stride;
        reached.height = plane.height;
    }
    FM_StillReached_emit(&reached);
}

#if defined(XPP_STILL_SHARED_RESIZE) && defined(XPP_STILL_SMALL_PREVIEW)
volatile unsigned int FM_XppStill_smallRuns, FM_XppStill_smallBusy;

/* A tail of the begin handler, not of its frame: see FM_XppStill_smallPrepare. */
static __attribute__((noinline)) void run_small(const unsigned char *request)
{
    const unsigned char *shot;
    const unsigned int *channel = FM_XppStill_smallPrepare(request, &shot);
    if (!channel)
        return;
    /* Another task's run still owns the passes: keep stock's preview, never wait here. */
    if (!__sync_bool_compare_and_swap(&running, 0, 1)) {
        ++FM_XppStill_smallBusy;
        return;
    }
    FM_XppStillRunStarting_emit(&(struct FM_XppStillRunStarting){.small = true});
    int taking = run_passes(0, channel, 0, shot, true, 0);
    FM_XppStillRunFinished_emit();
    __sync_lock_release(&running);
    if (taking > 0) {
        ++FM_XppStill_smallRuns;
        FM_XppStill_smallFinish();
    }
}
#endif

static int dropped;         /* the begin handler's task only */
void FM_XppStill_dropFrame(void) { dropped = 1; }
void FM_XppStill_keepFrame(void) { dropped = 0; }

/* The begin handler: the chain for a main still in REC, then stock begin (same event). Outside REC
 * nothing but the stock call runs: no counter, no read of the event. */
void xpp_still_begin(struct xpp_async_event *event)
{
    unsigned char *state, *request = 0;
    if (!XPP_STILL_MODE_ALLOWED(ui_mode)) {
        metadata_begin_compression(event);
        return;
    }
    ++xpp_still_begins;
    if (event && (state = *(unsigned char **)((unsigned char *)event + 0x14)) != 0)
        request = *(unsigned char **)(state + 0x20);
#if defined(XPP_STILL_SHARED_RESIZE) && defined(XPP_STILL_SMALL_PREVIEW)
    if (request)
        run_small(request);
#endif
    const unsigned int *channel = request ? (const unsigned int *)(request + 0xa0) : 0;
    if (channel && main_window(channel[3], channel[4], request[0xc] == 1)) {
        ++xpp_still_mains;
#ifdef XPP_STILL_TRACE
        {
            unsigned int core;
            __asm__ volatile("mrc p15, 0, %0, c0, c0, 5" : "=r"(core));
            xpp_still_trace.kind = request[0xc];
            xpp_still_trace.primary = request[0xc] == 1;
            xpp_still_trace.main_still = 1;
            xpp_still_trace.refused = 0;
            xpp_still_trace.plane_error = 0;
            xpp_still_trace.width = channel[3];
            xpp_still_trace.height = channel[4];
            xpp_still_trace.core = core & 3u;
            xpp_still_trace.tcb = (unsigned int)tx_current_threads[core & 3u];
            xpp_still_trace.priority = xpp_still_trace.tcb ? *(volatile unsigned int *)(xpp_still_trace.tcb + 0x2c) : 0;
        }
#endif
        dropped = 0;
        still_reached(request);
        if (dropped) {
            metadata_begin_compression(event);
            return;
        }
#ifdef XPP_STILL_SHARED_RESIZE
        if (!FM_XppStill_takeResize(request))
            run(request, channel, 0);
#else
        run(request, channel, 0);
#endif
    }
    metadata_begin_compression(event);
}
FM_HOOK_PTR((unsigned int)xpp_still_begin_slot, xpp_still_begin, &metadata_begin_compression, FM_PHASE_STARTUP);
