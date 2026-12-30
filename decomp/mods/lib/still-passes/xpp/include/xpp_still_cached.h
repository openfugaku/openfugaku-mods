#ifndef XPP_STILL_H
#define XPP_STILL_H

#include "xpp_still_binding.h"
/* lib/still-passes/xpp: the X-Processor Pro still-pass chain (x100f-212), the counterpart of the X70's
 * lib/still-passes. It owns the still JPEG request's begin-handler slot (X100F 0x28b7480, stock
 * metadata_begin_compression 0x28b53e0, delivered by SEG7) once per card, and on the main still's
 * request (channel width >= 3008, or an exact 1:1 M/S square: never the 160 thumbnail, the 320 preview or the
 * 1920 RAF preview) runs every linked pass
 * in ascending order on the developed plane, then stock begin with the same event (it programs the
 * encoder). Passes enroll their descriptors at startup.
 *
 * Order: COLOR CHROME / FX BLUE 100, TONE EFFECTS 120,
 * CLARITY 220, HALATION 300, MIST FILTER 350, LIGHT LEAKS 400,
 * FILM BORDERS 500, DATE STAMP 900, MATTE 950 (X-Processor 4).
 *
 * The provider offers the developed picture to the shared stages. It owns
 * cache maintenance, any conversion to canonical Y0 Y1 Cb Cr, and the
 * restoration of the stock packing before the encoder reads the result.
 * With every pass off, the stock adapter leaves the plane and scratch alone.
 * Stage code uses core registers on the metadata task.
 */

/* Byte offsets of Y0 | Y1 << 8 | Cb << 16 | Cr << 24 inside a 4-byte pair. */
#define XPP_ORDER_Y0Y1CBCR 0x03020100u      /* the X70's packed order (canonical) */
#define XPP_ORDER_YUYV     0x03010200u      /* Y0 Cb Y1 Cr */
#define XPP_ORDER_UYVY     0x02000301u      /* Cb Y0 Cr Y1 */
#define XPP_ORDER_Y0Y1CRCB 0x02030100u      /* the plane-probe bands' Cb/Cr-swapped readings */
#define XPP_ORDER_YVYU     0x01030200u      /* Y0 Cr Y1 Cb */
#define XPP_ORDER_VYUY     0x00020301u      /* Cr Y0 Cb Y1 */
/* THE BYTE-ORDER SWITCH (camera test I blocker 1). The plane-probe card's photo names the order
 * (decode_probe.py VERDICT); set it here, or build with --define XPP_PLANE_ORDER=XPP_ORDER_.... Until
 * then: the X70's own packed order, the most likely, UNPROVEN on XPP. */
#ifndef XPP_PLANE_ORDER
#define XPP_PLANE_ORDER XPP_ORDER_Y0Y1CBCR
#endif
/* The order in force: a variable so one build is checked in every candidate order (unicorn).
 * xpp_chrome_plane_order is the same word (lib/color-chrome/xpp/pass.c's name). */
extern volatile unsigned int xpp_still_plane_order;

/* The load phase of the begin-slot word hook: the earliest phase of the slot's stock reader. Default: startup
 * (a resident slot). A target whose slot lies in an overlay bank sets FM_PHASE_OVERLAYS in its header. */
#ifndef XPP_STILL_BEGIN_SLOT_PHASE
#define XPP_STILL_BEGIN_SLOT_PHASE FM_PHASE_STARTUP
#endif

/* The narrowest request the chain treats as a main still. Default: 3008, IMAGE SIZE S 3:2 / 16:9 (thumbnail 160,
 * preview 320). A target header may lower it to its smallest main-still width (x100f-212.h). */
#ifndef XPP_STILL_MIN_WIDTH
#define XPP_STILL_MIN_WIDTH 3008u
#endif
extern const unsigned int xpp_still_min_width;      /* XPP_STILL_MIN_WIDTH, for the checks */
/* Square IMAGE SIZEs narrower than that (1:1 M and S), admitted only as exact w x w windows of a primary
 * request (kind byte request + 0xc == 1): XPP_STILL_SQUARE_SIZES, a comma list of widths, in a target header.
 * Undefined (the default): none. */
#ifndef XPP_STILL_SOURCE_INDEX
#define XPP_STILL_SOURCE_INDEX 5u
#endif
#ifndef XPP_STILL_MAX_WIDTH
#define XPP_STILL_MAX_WIDTH 6000u
#endif
#ifndef XPP_STILL_MAX_HEIGHT
#define XPP_STILL_MAX_HEIGHT 4000u
#endif
#ifndef XPP_STILL_MAX_PITCH
#define XPP_STILL_MAX_PITCH 12288u          /* pixels */
#endif
/* Where a plane may lie (X100F research notes "camera test I", EMULATOR-BRINGUP section 25). The descriptor's
 * source is a bus address; the main picture is at 0x80000000, the start of DRAM bank 1. The CPU sees bank 1
 * only while the firmware powers it for a shot: 0xc68a88 maps VA 0x80000000..0xc0000000 = PA (supersections,
 * RW, XN, write-back) and 0xc689d4 removes the mapping afterwards. So the whole plane must lie in bank 1
 * or in high bank 0 (above every firmware unit and the mod region), and every MiB of it must be mapped
 * right now in the kernel's live first-level table (xpp_still_mapped_rw); anything else is refused. */
#ifndef XPP_STILL_BANK0_LO
#define XPP_STILL_BANK0_LO 0x02c00000u
#endif
#ifndef XPP_STILL_BANK0_HI
#define XPP_STILL_BANK0_HI 0x40000000u
#endif
#ifndef XPP_STILL_BANK1_LO
#define XPP_STILL_BANK1_LO 0x80000000u
#endif
#ifndef XPP_STILL_BANK1_HI
#define XPP_STILL_BANK1_HI 0xc0000000u
#endif
/* 0 when [address, address + bytes) is mapped VA == PA, privileged read/write, Normal memory. */
int xpp_still_mapped_rw(unsigned int address, unsigned int bytes);

/* The window the encoder reads (request + 0xa0). */
struct xpp_still_plane {
    unsigned char *base;            /* first pixel of the window */
    unsigned int width, height;     /* pixels; width even */
    unsigned int stride;            /* bytes per row = 2 * pitch */
    unsigned int order;             /* byte order of the window during this pass */
};
/* The request's window: 0, or -22 (refused: the chain then runs no pass). */
int xpp_still_plane_of(const unsigned char *request, struct xpp_still_plane *out);

/* Continuous drive (CH / CL): the X70's lib/still-passes users skip every pass but the date stamp
 * (ui_input_settings.cont_mode == 1), so a burst keeps its frame rate. A target header that has located
 * its drive setting defines XPP_STILL_DRIVE_CONTINUOUS() (an expression, nonzero in continuous drive), or, in a
 * target file, XPP_STILL_BURST_DRIVES: the values of input_cont_mode that are continuous drive. With neither (the
 * default), nothing is skipped. xpp_still_burst = 1 when the latest main still was taken in continuous drive and the
 * chain skipped its passes. */
#if defined(XPP_STILL_BURST_DRIVES) && !defined(XPP_STILL_DRIVE_CONTINUOUS)
extern volatile unsigned char input_cont_mode;
static inline unsigned int xpp_still_burst_drive(void)
{
    static const unsigned char drives[] = {XPP_STILL_BURST_DRIVES};
    unsigned int mode = input_cont_mode, k;
    for (k = 0; k < sizeof drives; ++k)
        if (drives[k] == mode)
            return 1;
    return 0;
}
#define XPP_STILL_DRIVE_CONTINUOUS() xpp_still_burst_drive()
#endif
extern volatile unsigned int xpp_still_burst;

#define XPP_STILL_PASS_COLOR 100u
#define XPP_STILL_PASS_TONE 120u        /* tone-effects/xpp: VIGNETTE, ROLLOFF, MONOCHROMATIC COLOR, SPLIT TONING */
#define XPP_STILL_PASS_SMOOTH 180u      /* smooth-skin: before texture, as in xpp_still_request.h */
#define XPP_STILL_PASS_LOCAL_CONTRAST 220u
#define XPP_STILL_PASS_TEXTURE 200u
#define XPP_STILL_PASS_LIGHT 300u
#define XPP_STILL_PASS_DIFFUSION 350u
#define XPP_STILL_PASS_LEAK 400u
#define XPP_STILL_PASS_BORDER 500u
#define XPP_STILL_PASS_STAMP 900u
#define XPP_STILL_PASS_MATTE 950u       /* matte: around the finished picture, its frame and stamp included */



/* Time (X100F research notes (epic2k)). The chain runs on the begin handler's task: comp (id 0x26, ThreadX priority 9,
 * core 0, 3 KB stack; it sleeps while the encoder runs, so stock never keeps it busy). Every capture worker
 * (saclac 5, imgdc 5, calc 6, reccont 6, recbkfrm 6, dcfcc 6, mediamsg 2) outranks it and preempts it, but
 * nothing below it on core 0 runs while it computes: uilib, dpof, playsub, mujin, book (9; no time slicing),
 * media (10), the card task (11, whose 25 ms clock posts fill its 48-entry mailbox in 1.2 s), redeye (12).
 * So the chain bounds each stretch: past XPP_STILL_SLICE_MS (checked before every stage call and settle) it sleeps
 * XPP_STILL_REST_MS (dispatch_delay_request: two kernel ticks, 10..20 ms), then re-checks that the window is still
 * mapped (bank 1 is mapped only for a shot) and stops the run if it is not. So a stretch is at most the slice
 * plus one stage call or settle step. Every long final draw is split into bounded steps the chain calls again
 * (XPP_STILL_ROWS_AGAIN: DATE STAMP, FILM BORDERS' units, LIGHT LEAKS' 16-row steps), as HALATION's mask and MIST FILTER's
 * units are (XPP_STILL_SETTLE_AGAIN); the longest call left is HALATION's mask step (emulator 60 ms), so the slice is
 * 50 ms and a stretch stays within about 110 ms (x100f-slices: stacked sweep, xpp_still_call_max). Counters: xpp_still_yields (sleeps, latest run), xpp_still_max_slice (longest
 * stretch in ms, since boot), xpp_still_aborted (runs stopped because the window went away). */
#ifndef XPP_STILL_SLICE_MS
#define XPP_STILL_SLICE_MS 50u
#endif
#ifndef XPP_STILL_REST_MS
#define XPP_STILL_REST_MS 1u
#endif
extern volatile unsigned int xpp_still_yields, xpp_still_max_slice, xpp_still_aborted;


/* Last main-still run, for the checks: begins = begin-slot calls; mains = of them main-still sized;
 * refused = mains whose window was refused; ran = bit k set when chain pass k ran on the latest main
 * (its active() said yes; bits 0 COLOR CHROME, 1 CLARITY, 2 unused, 3 HALATION, 4 LIGHT LEAKS, 5 FILM BORDERS,
 * 6 DATE STAMP, 7 MIST FILTER, 8 TONE EFFECTS, 11 MATTE: the bits from before MIST FILTER joined are kept); permuted = 1 when the latest main was rewritten to the
 * canonical order; walks = fused walks of the window the latest main took (0: plane never touched). */
extern volatile unsigned int xpp_still_begins, xpp_still_mains, xpp_still_refused, xpp_still_ran,
    xpp_still_permuted, xpp_still_walks;

/* ---- The effect arena: the passes' working memory (lib/still-passes/xpp arena.c). ----
 * One block of the body's backing (below), 64-byte aligned, taken and given back on the UI task (xpp_still_arena_sync);
 * a run may take one the build placed itself. Stock's heap is never asked in the shot window or an ISR (platform rules
 * 12, 17). It is held while any linked
 * XPP_STILL_ARENA pass is on (its active(), or RANDOM EFFECTS ON, which can draw HALATION, CLARITY or LIGHT LEAKS),
 * sized XPP_EFFECT_ARENA_BYTES, or XPP_EFFECT_ARENA_WIDE_BYTES while an XPP_STILL_ARENA_WIDE pass (MIST FILTER) is
 * on, and at least what DUAL focus peaking can need (FM_XppStillArenaShareAsked) while peaking DUAL is chosen
 * (refused, it falls back to the narrow size with peaking's room, then the narrow size alone, so the other passes
 * still run when MIST FILTER's wide part does not fit). The block comes from the target's backing (below):
 * peaking borrows it in live view and gives it back from S1 (focus-peaking/xpp), the chain owns it for a run, so
 * the two never use it at once and never both hold heap. All passes are off: no block, nothing ticks.
 * Until x100f-arena the chain took it per shot inside the shot window; with every effect on the request then failed
 * from the second shot (x100f-speedfx: under 16 KB of headroom), and the arena passes were silently skipped.
 *
 * State (xpp_arena_state): IDLE, LENT (peaking), RUN (a chain run), SYNC (the UI task resizing). The chain's run
 * takes IDLE -> RUN, waiting up to XPP_ARENA_WAIT_MS for peaking to give it back (it sets the recall); a run that
 * cannot have it, or finds it missing or too small, makes its arena passes sit the shot out and counts
 * xpp_still_arena_failed, as does a refused malloc in a sync. A refusal is retried on the UI task at the next
 * xpp_still_arena_changed() (every effect apply, every run's end, peaking dropping its own block). Never a crash.
 * xpp_effect_arena is the base while held (also between shots), 0 otherwise; xpp_effect_arena_bytes its size.
 * The arena is ordinary cached memory; no device reads or writes it. Its contents never live past one user's turn
 * (a run, or a peaking loan): nobody may rely on what is left in it.
 *
 * Layout (the fused walk keeps two passes' memory live at once): HALATION owns [0, XPP_EFFECT_ARENA_BYTES) from its
 * begin to its end: four cell planes, then column sums and accumulators. Its gather (extraction) writes
 * planes 0 and 1 only and its mask leaves the light in plane 2, which is all its rows stage reads. So:
 *   - LOW  [0, 2 planes): CLARITY's analysis scratch (its gather walk and settle, before halation's
 *     gather), the LIGHT LEAKS node field (built at its first rows call, after halation's mask; nothing
 *     may be left in LOW by a begin(): earlier walks overwrite it);
 *   - HIGH [2 planes, 4 planes): CLARITY's shot (its gather walk to its rows walk, which is halation's
 *     gather walk; halation's mask, which first writes planes 2 and 3, comes after);
 *   - WIDE [XPP_ARENA_WIDE, XPP_EFFECT_ARENA_WIDE_BYTES): MIST FILTER's own five planes and accumulators (only mist
 *     uses it; its other four planes are in LOW and HIGH, as before).
 * Each user asserts that its part fits (XPP_EFFECT_ARENA_SLICE, at the X100F capacities). */
#ifndef XPP_HALATION_CELLS
#define XPP_HALATION_CELLS 41750u       /* 250 x 167: L 3:2 (6000 x 4000) at 24-pixel cells */
#endif
#ifndef XPP_HALATION_COLUMNS
#define XPP_HALATION_COLUMNS 384u
#endif
#define XPP_HALATION_PLANE_BYTES (((XPP_HALATION_CELLS + 31u) & ~31u) * 2u)
#define XPP_ARENA_LOW 0u
#define XPP_ARENA_HIGH (2u * XPP_HALATION_PLANE_BYTES)
#define XPP_ARENA_HIGH_END (4u * XPP_HALATION_PLANE_BYTES)
/* Halation's four planes, column sums and accumulators. */
#define XPP_EFFECT_ARENA_BYTES (4u * XPP_HALATION_PLANE_BYTES + 3u * XPP_HALATION_COLUMNS * 4u)
#define XPP_EFFECT_ARENA_SLICE(bytes) _Static_assert((bytes) <= XPP_EFFECT_ARENA_BYTES, "effect arena slice fits")
/* MIST FILTER's wide part: five cell planes and X70_MIST_ACCUMULATORS(XPP_MIST_COLUMNS) words (lib/mist). Its
 * accumulators are sized for 272 cell columns: every X100F window fits at halation's cell (L 3:2 and 16:9 250,
 * M 3:2 212, M 16:9 265, S 16:9 251, 1:1 at most 200); a short synthetic window takes larger mist cells
 * (diffusion/). 41 KB less than XPP_HALATION_COLUMNS (384) would take. */
#ifndef XPP_MIST_COLUMNS
#define XPP_MIST_COLUMNS 272u
#endif
#define XPP_ARENA_WIDE XPP_EFFECT_ARENA_BYTES
#define XPP_ARENA_WIDE_PART (5u * XPP_HALATION_PLANE_BYTES + (XPP_MIST_COLUMNS * 93u + 2048u) * 4u)
#define XPP_EFFECT_ARENA_WIDE_BYTES (XPP_ARENA_WIDE + XPP_ARENA_WIDE_PART)
/* The arena's backing, one implementation per target (lib.json):
 *   - xp4/arena_backing.c (X-Processor 4): a buffer in the target's bulk region where the target declares
 *     XPP_STILL_ARENA_BULK, else stock's heap (malloc), where a take leaves at least 64 KB and is refused otherwise
 *     (too little for stock's largest screens: xp4/arena_backing.c);
 *   - arena_dram.c (X100F): the target's xpp_still_cached_arena, XPP_STILL_CACHED_ARENA_BYTES of cached DRAM stock
 *     never uses. Stock's heap is too small for the wide arena beside stock's own peak on the X100F (the camera's
 *     heap reaches 1,573,376 bytes; stock alone extends it to 881,748 bytes when the camera turns to portrait:
 *     halation README, X100F camera result), so the arena takes no heap there.
 * take: a block of at least `bytes` (UI task), or 0; give: hands a taken block back. */
void *xpp_still_arena_backing_take(unsigned int bytes);
void xpp_still_arena_backing_give(void *block);
/* A backing the build placed, which a run may take itself: never refused, never stock's. 0 when stock's heap backs it. */
int xpp_still_arena_backing_placed(void);
/* Nonzero while stock may still write a shot this chain has finished with, where the body can tell. */
int xpp_still_arena_backing_shot_window(void);
#ifndef XPP_ARENA_WAIT_MS
#define XPP_ARENA_WAIT_MS 2000u         /* a run waits this long at most for peaking to give the arena back */
#endif
enum { XPP_ARENA_IDLE, XPP_ARENA_LENT, XPP_ARENA_RUN, XPP_ARENA_SYNC };
extern unsigned char *volatile xpp_effect_arena;
extern volatile unsigned int xpp_effect_arena_bytes, xpp_arena_state;
/* Refusals (a sync's malloc, a run without the arena); takes, gives back; runs that waited for a loan. */
extern volatile unsigned int xpp_still_arena_failed, xpp_still_arena_takes, xpp_still_arena_frees, xpp_still_arena_waits;
/* UI task: size the arena to what the passes and peaking need now (take, resize, give back). */
void xpp_still_arena_sync(void);
/* Any task: the passes' or peaking's need may have changed; xpp_still_arena_sync runs on the UI task (posted once). */
void xpp_still_arena_changed(void);
/* The chain (its task): the arena's size for a run, or 0 below the narrow part (then its arena passes sit the shot
 * out); and its end. */
unsigned int xpp_still_arena_run_begin(unsigned int need);
void xpp_still_arena_run_end(void);
/* The bytes the passes need now (chain.c): 0, the narrow part or the wide part; _parts also
 * gives the need without MIST FILTER's wide part. */
unsigned int xpp_still_arena_need(void);
unsigned int xpp_still_arena_need_parts(unsigned int *without_wide);
/* Peaking's loan (UI task; focus-peaking/xpp references these weakly). mode: 0 = no arena is wanted (use your own
 * heap block), 1 = the arena is (borrow it, never take heap of your own). borrow: the base, or 0 = not now (in a
 * run, recalled, missing or too small; try again later). recalled: give it back (or drop your own block) now. */
int xpp_still_arena_mode(void);
unsigned char *xpp_still_arena_borrow(unsigned int bytes);
void xpp_still_arena_giveback(void);
int xpp_still_arena_recalled(void);
/* ---- Heap work outside the shot window (x100f-heap2, review P1/P2), for every still effect's heap user. ----
 * xpp_heap_window(): 1 while a heap take or give-back must wait: from S1 (ui_capture_state) through the whole shot
 * window as the backing sees it (on the X100F lib/cardio's: capture active, S1 / m70 9 and 13, the bank-1 still in flight
 * 0xfb4104, the DCF save, and its quiet time). xpp_heap_defer(cb), any task (lock-free): run cb on the UI task once the
 * window is open; lib/settings' timer (300 ms, always running) polls (xpp_heap_poll) and posts the drain, so nothing is
 * stranded when no later shot or apply comes. A callback re-checks the window itself (it may defer again). Each entry
 * is retried for XPP_HEAP_DEFER_TICKS polls, then dropped and counted. xpp_heap_post(cb): x70_menu_post, deferred when
 * the queue refuses it. Counters xpp_heap_defer_counts: [0] deferred, [1] run, [2] dropped (table full or too old). */
#define XPP_HEAP_DEFER_SLOTS 8u
#define XPP_HEAP_DEFER_TICKS 600u        /* ~3 minutes of lib/settings ticks */
int xpp_heap_window(void);
void xpp_heap_defer(void (*callback)(void));
void xpp_heap_post(void (*callback)(void));
void xpp_heap_poll(void);
extern volatile unsigned int xpp_heap_defer_counts[3];
/* At the top of a UI-task function that takes or gives back heap: 1 = the window is closed, `again` was deferred (return
 * now). */
static inline int xpp_heap_wait(void (*again)(void))
{
    if (!xpp_heap_window())
        return 0;
    xpp_heap_defer(again);
    return 1;
}
#endif
