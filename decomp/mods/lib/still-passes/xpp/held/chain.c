/* lib/still-passes/xpp: the still-pass chain on the X-Processor Pro (include/xpp_still.h).
 *
 * Seam (X100F research notes section 2, HANDOFF "camera test I"): a word hook on the
 * still JPEG request's begin-handler slot 0x28b7480 (stock metadata_begin_compression 0x28b53e0), in
 * unit-7 sub-unit id 2 [0x28b2000, 0x28b9000), which SEG7 patches on the pager's first mapper call
 * (EMULATOR-BRINGUP section 16). The hook is an ordinary AAPCS C function called as stock calls the
 * slot: event + 0x14 -> state, state + 0x20 -> request (read from 0x28b53e0). Stock begin runs once per
 * request (retries re-submit without it), so each plane is processed once; the hook always ends in
 * stock begin with the same event. Thumbnail (160) and preview (320) requests never run a pass.
 *
 * Earlier, color-chrome/xpp hooked the slot itself; it is now the chain's first pass. plane-probe/xpp
 * (a diagnostic card) still hooks the slot on its own and must not share a card with this library
 * (cardkit refuses two hooks on one word).
 */
#if defined(__arm__) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif
#include "x70mod.h"
#include "../include/xpp_still.h"
#include "../include/xpp_still_memory.h"
#include "../include/xpp_still_offer.h"
#include "../include/xpp_shuffle.h"
#include "../include/fm_still_queries.h"
#include "fm_caches.h"
#include "../include/fm_xpp_still_looks.h"
#include "fm_look_order.h"



struct xpp_async_event;     /* begin's argument: event + 0x14 -> state; state + 0x20 -> request */
#ifdef XPP_STILL_LONG_CALL_BEGIN
extern __attribute__((long_call)) void metadata_begin_compression(struct xpp_async_event *event);
#else
extern void metadata_begin_compression(struct xpp_async_event *event);
#endif
extern const char xpp_still_begin_slot[];
extern unsigned int *volatile xpp_l1_table_ptr;          /* 0x5bacc: the kernel's first-level table (0x108000) */
#ifdef XPP_STILL_DRIVE_CONTINUOUS
extern const volatile unsigned char input_settings[];     /* the live UI/REC input state (read only) */
#endif
extern int dispatch_delay_request(unsigned int milliseconds);     /* 0xcca5b8: dly_tsk, 0 = yield */
extern int dispatch_elapsed_milliseconds(unsigned int since);   /* 0xccb650: kernel ticks x 10 */

volatile unsigned int xpp_still_plane_order = XPP_PLANE_ORDER;
extern volatile unsigned int xpp_chrome_plane_order __attribute__((alias("xpp_still_plane_order")));
volatile unsigned int xpp_still_begins, xpp_still_mains, xpp_still_refused, xpp_still_ran, xpp_still_permuted,
    xpp_still_walks, xpp_still_burst;
const unsigned int xpp_still_min_width = XPP_STILL_MIN_WIDTH;
volatile unsigned int xpp_still_yields, xpp_still_max_slice, xpp_still_aborted;
/* A place for each look the chain can have. */
#define PASSES ((unsigned int)FM_XPP_STILL_PLACES)

/* Longest single call in ms (since boot) per pass (index into passes[]) and kind: 0 rows, 1 gather, 2 settle, 3 begin, 4 end. */
volatile unsigned int xpp_still_call_max[PASSES * 5 + 1];   /* the last: the cache maintenance of a strip */
static void call_note(unsigned int pass, unsigned int kind, unsigned int since)
{
    unsigned int spent = (unsigned int)dispatch_elapsed_milliseconds(0) - since;
    if (spent > xpp_still_call_max[pass * 5 + kind])
        xpp_still_call_max[pass * 5 + kind] = spent;
}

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

/* XPP_STILL_SOURCE_CROP: the body's aspect-ratio mod crops only the encoder's read window, so the passes lay out on
 * that saved window (FM_StillSavedWindowAsked), as on the X70. */
#ifdef XPP_STILL_SOURCE_CROP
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
#endif

#include "../include/xpp_still_windows.h"

int xpp_still_plane_of(const unsigned char *request, struct xpp_still_plane *out)
{
    const unsigned int *channel = (const unsigned int *)(request + 0xa0);
    unsigned int pitch = channel[0], x = channel[1], y = channel[2];
    unsigned int width = channel[3], height = channel[4], source = channel[XPP_STILL_SOURCE_INDEX];
#ifdef XPP_STILL_MEM_TYPE_INDEX
    if (channel[XPP_STILL_MEM_TYPE_INDEX])
        return -22;
#endif
    if (!source || (source & 3) || !width || (width & 1) || (x & 1) || width > XPP_STILL_MAX_WIDTH || !height ||
        height > XPP_STILL_MAX_HEIGHT || pitch > XPP_STILL_MAX_PITCH || x > pitch || width > pitch - x ||
        y > XPP_STILL_MAX_HEIGHT ||
#ifdef XPP_STILL_SOURCE_WINDOWS
        !xpp_still_in_windows(source, pitch * 2, y + height) ||
#elif !defined(XPP_STILL_NO_BANK1)
        !(in_window(source, XPP_STILL_BANK1_LO, XPP_STILL_BANK1_HI, pitch * 2, y + height) ||
          in_window(source, XPP_STILL_BANK0_LO, XPP_STILL_BANK0_HI, pitch * 2, y + height)) ||
#else
        !in_window(source, XPP_STILL_BANK0_LO, XPP_STILL_BANK0_HI, pitch * 2, y + height) ||
#endif
        xpp_still_mapped_rw(source, pitch * 2 * (y + height)))
        return -22;
    out->stride = pitch * 2;
    out->base = (unsigned char *)source + y * out->stride + x * 2;
    out->width = width;
    out->height = height;
    out->order = xpp_still_plane_order;
#ifdef XPP_STILL_SOURCE_CROP
    crop_plane(out, x, y);
#endif
    return 0;
}

#include "../include/xpp_still_registry.h"

static void maintain(const struct xpp_still_plane *plane, unsigned int first, unsigned int end, int invalidate)
{
    unsigned char *rows = plane->base + first * plane->stride;
    unsigned int bytes = (end - first - 1) * plane->stride + plane->width * 2;
    unsigned int t0 = (unsigned int)dispatch_elapsed_milliseconds(0);
    if (first >= end)
        return;
    /* The stock plane's rows. */
    if (invalidate)
        FM_Caches_transferEnclosing(rows, bytes, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_MAY_WALK);
    else
        FM_Caches_transferEnclosing(rows, bytes, FM_CACHES_CLEAN, FM_CACHES_MAY_WALK);
    call_note(PASSES, 0, t0);
}

/* ---- Stretches (xpp_still.h "Time"). ---- */
static unsigned int stretch_since, window_source, window_bytes;

static void stretch_begin(void)
{
    stretch_since = (unsigned int)dispatch_elapsed_milliseconds(0);
}

/* The end of a stretch: its length into xpp_still_max_slice. */
static void stretch_measure(void)
{
    unsigned int spent = (unsigned int)dispatch_elapsed_milliseconds(0) - stretch_since;
    if (spent > xpp_still_max_slice)
        xpp_still_max_slice = spent;
}

/* Before a stage call or a settle: past XPP_STILL_SLICE_MS, sleep so the tasks below comp run, then make sure the window is still
 * mapped. Nonzero = stop the run (the window went away while comp slept). */
static int stretch_check(void)
{
    if ((unsigned int)dispatch_elapsed_milliseconds(0) - stretch_since < XPP_STILL_SLICE_MS)
        return 0;
    stretch_measure();
    ++xpp_still_yields;
    (void)dispatch_delay_request(XPP_STILL_REST_MS);
    stretch_begin();
    return xpp_still_mapped_rw(window_source, window_bytes) != 0;
}

/* xpp_still_ran's bits: a pass keeps the bit it had before MIST FILTER (order 350) and TONE EFFECTS (120) joined;
 * mist is bit 7, tone bit 8, smooth skin bit 9, matte bit 11 (10 is the film table's in leased/chain.c). */
static unsigned int published(unsigned int ran)
{
    static const FM_XppStillBit bits[] = {
        {FM_LOOK_COLOR, 0},
        {FM_LOOK_TONE, 8},
        {FM_LOOK_SMOOTH, 9},
        {FM_LOOK_TEXTURE, 2},
        {FM_LOOK_LOCAL_CONTRAST, 1},
        {FM_LOOK_LIGHT, 3},
        {FM_LOOK_DIFFUSION, 7},
        {FM_LOOK_LEAK, 4},
        {FM_LOOK_BORDER, 5},
        {FM_LOOK_STAMP, 6},
        {FM_LOOK_MATTE, 11},
    };
    return still_bits(bits, sizeof bits / sizeof *bits, ran);
}
/* The arena parts a pass uses (include/xpp_still.h "Layout"). */
enum { PART_NARROW = 1u, PART_WIDE = 2u };
static unsigned int parts_of(const FM_StillFeature *p)
{
    const uint32_t storage = FM_XppStillStorage(p);
    if (!(storage & XPP_STILL_ARENA))
        return 0;
    return (storage & XPP_STILL_ARENA_WIDE) ? PART_WIDE : PART_NARROW;
}
/* The arena these parts need (0: none). */
static unsigned int arena_for(unsigned int parts)
{
    return (parts & PART_WIDE) ? XPP_EFFECT_ARENA_WIDE_BYTES : (parts & PART_NARROW) ? XPP_EFFECT_ARENA_BYTES : 0u;
}
/* Latch every pass before any is asked; *parts = the arena parts the taken ones use. */
static unsigned int wanted(const FM_StillShot *shot, unsigned int *parts, const void *settings[PASSES])
{
    unsigned int k, mask = 0;
    *parts = 0;
    for (k = 0; k < PASSES; ++k) {
        const FM_StillFeature *p = passes[k];
        if (!p || !FM_StillVisible(p))
            continue;
        settings[k] = p->latch(shot);
        if (!settings[k])
            continue;
        mask |= 1u << k;
        *parts |= parts_of(p);
    }
    return mask;
}

/* UI task (arena.c's sync): what the linked arena passes need between shots. A pass that is on, and with RANDOM
 * EFFECTS ON every narrow one (its draw can turn HALATION, CLARITY or LIGHT LEAKS on for a shot).
 * *without_wide: the same without MIST FILTER's wide part (the size the sync falls back to). */
unsigned int xpp_still_arena_need_parts(unsigned int *without_wide)
{
    unsigned int k, parts = 0;
    int shuffle = xpp_shuffle_enabled();
    for (k = 0; k < PASSES; ++k) {
        const FM_StillFeature *p = passes[k];
        unsigned int part;
        if (!p || !(part = parts_of(p)))
            continue;
        if (!FM_StillVisible(p))
            continue;
        if (!p->wanted || p->wanted() || (shuffle && part != PART_WIDE))
            parts |= part;
    }
    if (without_wide)
        *without_wide = arena_for(parts & ~PART_WIDE);
    return arena_for(parts);
}
unsigned int xpp_still_arena_need(void) { return xpp_still_arena_need_parts(0); }

static void run_passes(const unsigned char *request)
{
    struct xpp_still_plane plane;
    const unsigned int *channel = (const unsigned int *)(request + 0xa0);
    unsigned int k, ran, walks = 0, burst = 0, parts, arena, have = 0;
    unsigned int narrow_ok = 0, wide_ok = 0;
    int stopped = 0;
    const void *settings[PASSES] = {0};
    xpp_still_permuted = 0;
    xpp_still_yields = 0;
#ifdef XPP_STILL_DRIVE_CONTINUOUS
    burst = (XPP_STILL_DRIVE_CONTINUOUS()) ? 1u : 0u;
#endif
    xpp_still_burst = burst;
    /* Every pass off: the plane, the page table and the heap are never touched. */
    const FM_XppStillSource source = {.origin = FM_STILL_CAPTURE, .request = request, .channel = channel};
    const FM_StillShot shot = {
        .origin = FM_STILL_CAPTURE, .output = FM_STILL_JPEG,
        .drive = burst ? FM_STILL_CONTINUOUS : FM_STILL_SINGLE, .source = &source,
    };
    ran = wanted(&shot, &parts, settings);
    arena = arena_for(parts);
    xpp_still_ran = published(ran);
    xpp_still_walks = 0;
    if (!ran)
        return;
    if (xpp_still_plane_of(request, &plane)) {
        ++xpp_still_refused;
        xpp_still_ran = 0;
        return;
    }
    window_source = channel[XPP_STILL_SOURCE_INDEX];
    window_bytes = channel[0] * 2u * (channel[2] + channel[4]);
    FM_XppStillPlaneOpening_emit(&(struct FM_XppStillPlaneOpening){(const void *)window_source, window_bytes});
    /* The arena (arena.c): held on the UI task while an arena pass is on, never taken here; 0 = they sit out. */
    if (arena) {
        have = xpp_still_arena_run_begin(arena);
        narrow_ok = have >= XPP_EFFECT_ARENA_BYTES;
        wide_ok = have >= XPP_EFFECT_ARENA_WIDE_BYTES;
    }
    stretch_begin();
    FM_StillXppStock stock = {
        .plane = &plane, .arena = xpp_effect_arena,
        .arena_bytes = narrow_ok ? FM_XppStillArena_plan.scratch : 0,
        .check_slice = stretch_check, .maintain = maintain,
    };
    for (k = 0; k < PASSES; ++k) {
        if (!(ran >> k & 1u))
            continue;
        unsigned int part = parts_of(passes[k]);
        if ((part == PART_NARROW && !narrow_ok) || (part == PART_WIDE && !wide_ok))
            continue;
        FM_StillResult result = FM_StillXppRunStock(&stock, &portable_entries[k], settings[k],
                                                   &shot, false, &walks, &xpp_still_permuted);
        if (result == FM_STILL_WITHHELD) {
            stopped = 1;
            break;
        }
    }
    stretch_measure();
    FM_XppStillPlaneClosed_emit();
    if (arena)
        xpp_still_arena_run_end();
    if (stopped)
        ++xpp_still_aborted;
    xpp_still_walks = walks;
}

/* RANDOM EFFECTS (xpp_shuffle.h): its drawn look is latched for this run before any pass is asked, and dropped after. */
static void run(const unsigned char *request)
{
    unsigned int burst = 0;
#ifdef XPP_STILL_DRIVE_CONTINUOUS
    burst = (XPP_STILL_DRIVE_CONTINUOUS()) ? 1u : 0u;
#endif
    FM_XppStillRunStarting_emit(&(struct FM_XppStillRunStarting){.burst = burst != 0});
    run_passes(request);
    FM_XppStillRunFinished_emit();
}

#ifdef XPP_STILL_SQUARE_SIZES
static const unsigned short squares[] = {XPP_STILL_SQUARE_SIZES};
#endif

/* A main still: at least xpp_still_min_width wide, or (XPP_STILL_SQUARE_SIZES) a primary request whose window
 * is exactly one of the square sizes. Thumbnail (160 x 120), preview (320 x 240) and the RAF preview
 * (1920 x 1280) never qualify. */
static int main_still(const unsigned char *request)
{
    const unsigned int *channel = (const unsigned int *)(request + 0xa0);
#ifdef XPP_STILL_SQUARE_SIZES
    unsigned int k;
#endif
    if (request[0xc] != 1)
        return 0;
    if (channel[3] >= xpp_still_min_width)
        return 1;
#ifdef XPP_STILL_SQUARE_SIZES
    for (k = 0; k < sizeof squares / sizeof *squares; ++k)
        if (channel[3] == squares[k] && channel[4] == squares[k])
            return 1;
#endif
    return 0;
}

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

static FM_StillPlaneWindow window_of(const unsigned int *channel)
{
    return (FM_StillPlaneWindow){
        .address = channel[XPP_STILL_SOURCE_INDEX], .stride = channel[0] * 2u,
        .window = {channel[1], channel[2], channel[3], channel[4]},
    };
}

static void small_reached(const unsigned char *request)
{
    struct FM_StillSmallReached reached = {.plane = window_of((const unsigned int *)(request + 0xa0))};
    const FM_StillPlaneWindow *plane = &reached.plane;
    if (plane->address && !(plane->address & 3u) &&
        !xpp_still_mapped_rw(plane->address, plane->stride * (plane->window.y + plane->window.height)))
        reached.pixels = (void *)plane->address;
    FM_StillSmallReached_emit(&reached);
}

/* fm_still_source.h */
bool FM_StillSourceOf(const FM_StillShot *shot, FM_StillSource *source)
{
    const unsigned int *channel = FM_XppStillSourceOf(shot)->channel;
    if (!channel || !channel[XPP_STILL_SOURCE_INDEX])
        return false;
    *source = (FM_StillSource){.encode = channel, .plane = window_of(channel)};
    return true;
}

bool FM_StillPlaneAccepted(const FM_StillPlaneWindow *plane)
{
    enum { CHANNEL = 0xa0 / 4 };
    unsigned int request[CHANNEL + 8] = {0};
    struct xpp_still_plane taken;
    request[CHANNEL] = plane->stride / 2u;
    request[CHANNEL + 1] = plane->window.x;
    request[CHANNEL + 2] = plane->window.y;
    request[CHANNEL + 3] = plane->window.width;
    request[CHANNEL + 4] = plane->window.height;
    request[CHANNEL + XPP_STILL_SOURCE_INDEX] = plane->address;
    return !xpp_still_plane_of((const unsigned char *)request, &taken);
}

void FM_StillSourceNarrow(const FM_StillSource *source, FM_StillRect window)
{
    unsigned int *channel = (unsigned int *)source->encode;     /* stock's request, in memory it writes itself */
    channel[1] = window.x;
    channel[2] = window.y;
    channel[3] = window.width;
    channel[4] = window.height;
}

bool FM_StillMemoryWritable(const void *memory, uint32_t bytes)
{
    return !xpp_still_mapped_rw((unsigned int)memory, bytes);
}

bool FM_StillSourceReplace(const FM_StillSource *source, const FM_StillPlaneWindow *plane)
{
    unsigned int *channel = (unsigned int *)source->encode;
    if (channel[XPP_STILL_SOURCE_INDEX] != source->plane.address)
        return false;
#ifdef XPP_STILL_MEM_TYPE_INDEX
    if (channel[XPP_STILL_MEM_TYPE_INDEX])
        return false;
#endif
    channel[0] = plane->stride / 2u;
    channel[XPP_STILL_SOURCE_INDEX] = plane->address;
    FM_StillSourceNarrow(source, plane->window);
    return true;
}

/* The begin handler: the chain for a main still, then stock begin (same event). */
void xpp_still_begin(struct xpp_async_event *event)
{
    unsigned char *state, *request = 0;
    ++xpp_still_begins;
    if (event && (state = *(unsigned char **)((unsigned char *)event + 0x14)) != 0)
        request = *(unsigned char **)(state + 0x20);
    if (request && main_still(request)) {
        ++xpp_still_mains;
        still_reached(request);
        run(request);
    } else if (request) {
        small_reached(request);
    }
    metadata_begin_compression(event);
}
FM_HOOK_PTR((unsigned int)xpp_still_begin_slot, xpp_still_begin, &metadata_begin_compression, XPP_STILL_BEGIN_SLOT_PHASE);
