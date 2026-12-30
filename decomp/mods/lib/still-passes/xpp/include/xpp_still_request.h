#ifndef XPP_STILL_H
#define XPP_STILL_H

#include "xpp_still_binding.h"
/* lib/still-passes/xpp: the X-Processor Pro still-pass chain, the counterpart of the X70's
 * lib/still-passes. It owns the still JPEG request's begin-handler slot once per card (the target
 * symbol xpp_still_begin_slot; stock metadata_begin_compression, both target symbols) and, on the
 * main still's request (channel width >= XPP_STILL_MIN_WIDTH), runs every linked pass in ascending
 * order on the developed plane, then stock begin with the same event (it programs the encoder).
 * X-T20 can run the chain at the stock resize seam so the two small JPEGs inherit the same pixels.
 * Passes do not hook: each enrolls its descriptor and order key at startup. The X-T20
 * 2.11 target can link CLARITY, COLOR CHROME, TONE EFFECTS and the five film-effect passes,
 * with effects-shuffle supplying per-shot choices.
 *
 * Order: COLOR CHROME / FX BLUE 100, TONE EFFECTS 120,
 * CLARITY 220, HALATION 300, MIST FILTER 350, LIGHT LEAKS 400,
 * FILM BORDERS 500, DATE STAMP 900.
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
/* THE BYTE-ORDER SWITCH. The target header sets it from its own plane check (the X-T20's
 * decomp/mods/clarity/README.md, "X-T20 plane byte order": the graph-board still's plane sample correlated
 * against the decoded JPEG). Until a target names one: the X70's own packed order. */
#ifndef XPP_PLANE_ORDER
#define XPP_PLANE_ORDER XPP_ORDER_Y0Y1CBCR
#endif
/* The order in force: a variable so one build is checked in every candidate order (the graph
 * board sets it before a shot). */
extern volatile unsigned int xpp_still_plane_order;

/* The narrowest request the chain treats as a main still; a target header sets it (X-T20: 3008,
 * IMAGE SIZE S 3:2; the thumbnail is 160 and the preview 320). */
#ifndef XPP_STILL_MIN_WIDTH
#define XPP_STILL_MIN_WIDTH 3008u
#endif
extern const unsigned int xpp_still_min_width;      /* XPP_STILL_MIN_WIDTH, for the checks */
/* Square IMAGE SIZEs narrower than that (1:1 M and S), admitted only as exact w x w windows of a
 * primary request (kind byte request + 0xc == 1): XPP_STILL_SQUARE_SIZES, a comma list of widths,
 * in a target header. Undefined (the default): none. */
#ifndef XPP_STILL_MAX_WIDTH
#define XPP_STILL_MAX_WIDTH 6000u
#endif
#ifndef XPP_STILL_MAX_HEIGHT
#define XPP_STILL_MAX_HEIGHT 4000u
#endif
#ifndef XPP_STILL_MAX_PITCH
#define XPP_STILL_MAX_PITCH 12288u          /* pixels */
#endif
/* The one mode the chain runs passes in, from the target header: a function-like switch over the
 * target symbol ui_mode. The default is the X-Processor Pro's REC value (3). */
#ifndef XPP_STILL_MODE_ALLOWED
#define XPP_STILL_MODE_ALLOWED(mode) ((mode) == 3u)
#endif
/* Where a plane may lie, from the target header: a window (lo, hi) in each DRAM bank the CPU may
 * read. The plane's source is a bus address; the main picture is at 0x80000000, the start of DRAM
 * bank 1 on the X100F, and the CPU sees bank 1 only while the firmware powers it for a shot. The
 * whole plane must lie in one window and every MiB of it must be mapped right now in the kernel's
 * live first-level table (xpp_still_mapped_rw); anything else is refused. A target with no bank-0
 * window defines both its bounds as 0. */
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

/* The stock JPEG request owned by the current REC pass walk, if any. */
const unsigned char *FM_XppStill_recRequest(void);

/* The developed window from request + 0xa0, narrowed to the encoder's source crop when present. */
struct xpp_still_plane {
    unsigned char *base;            /* first pixel of the window */
    unsigned int width, height;     /* pixels; width even */
    unsigned int stride;            /* bytes per row = 2 * pitch */
    unsigned int order;             /* byte order of the window during this pass */
    unsigned int converting_raw;    /* PLAY RAW CONVERSION, before JPEG request construction */
};
/* The request's window: 0, or -22 (refused: the chain then runs no pass). */
int xpp_still_plane_of(const unsigned char *request, struct xpp_still_plane *out);

/* Continuous drive (CH / CL): the X70's lib/still-passes users skip every pass but the date stamp
 * (ui_input_settings.cont_mode == 1), so a burst keeps its frame rate. A target header that has
 * located its drive setting defines XPP_STILL_DRIVE_CONTINUOUS() (an expression, nonzero in
 * continuous drive), a target file XPP_STILL_BURST_DRIVES (xpp_still_cached.h); with neither
 * (the default), nothing is skipped. xpp_still_burst = 1 when the
 * latest main still was taken in continuous drive and the chain skipped its passes. */
extern volatile unsigned int xpp_still_burst;

#define XPP_STILL_PASS_FILM_TABLE 60u
#define XPP_STILL_PASS_COLOR 100u
#define XPP_STILL_PASS_TONE 120u        /* tone-effects/xpp: VIGNETTE, ROLLOFF, MONOCHROMATIC COLOR, SPLIT TONING */
#define XPP_STILL_PASS_LOCAL_CONTRAST 220u
#define XPP_STILL_PASS_SMOOTH 180u
#define XPP_STILL_PASS_TEXTURE 200u
#define XPP_STILL_PASS_LIGHT 300u
#define XPP_STILL_PASS_DIFFUSION 350u
#define XPP_STILL_PASS_LEAK 400u
#define XPP_STILL_PASS_BORDER 500u
#define XPP_STILL_PASS_STAMP 900u



/* Time. The chain runs on comp (priority 9) or the qualified X-T20 resize
 * worker (priority 6). Tasks below the one running the chain wait while it
 * computes. The chain bounds each stretch: past XPP_STILL_SLICE_MS (checked
 * before every stage call and settle) it sleeps XPP_STILL_REST_MS (two kernel ticks, 10..20 ms),
 * then re-checks that the window is still mapped (bank 1 is mapped only for a shot) and stops the
 * run if it is not. Counters: xpp_still_yields (sleeps, latest run), xpp_still_max_slice (longest
 * stretch in ms, since boot), xpp_still_aborted (runs stopped because the window went away). */
#ifndef XPP_STILL_SLICE_MS
#define XPP_STILL_SLICE_MS 100u
#endif
#ifndef XPP_STILL_REST_MS
#define XPP_STILL_REST_MS 1u
#endif
extern volatile unsigned int xpp_still_yields, xpp_still_max_slice, xpp_still_aborted;

/* The passes' need may have changed. A leased memory holds nothing between runs. */
void xpp_still_arena_changed(void);


/* Last main-still run, for the checks: begins = begin-slot calls in REC; mains = of them main-still
 * sized; refused = mains whose window was refused; ran = bit k set when chain pass k ran on the
 * latest main (its active() said yes; bits 0 COLOR CHROME, 1 TONE EFFECTS, 2 CLARITY, 3 unused,
 * 4 HALATION, 5 LIGHT LEAKS, 6 FILM BORDERS, 7 DATE STAMP, 8 MIST FILTER); permuted = 1 when the
 * latest main was rewritten to the canonical order; walks = fused walks of the window the latest
 * main took (0: plane never touched). */
extern volatile unsigned int xpp_still_begins, xpp_still_mains, xpp_still_refused, xpp_still_ran,
    xpp_still_permuted, xpp_still_walks;

/* The graph-board trace (target-header switch XPP_STILL_TRACE): the last main still's request
 * channel, window, running task and a sample of the plane's words, so a test can name the plane's
 * byte order and geometry. Written only in REC, only for a main still. */
#ifdef XPP_STILL_TRACE
#define XPP_STILL_TRACE_ROWS 8u
#define XPP_STILL_TRACE_PIXELS 256u     /* pairs per sampled row */
struct xpp_still_trace {
    unsigned int channel[8];            /* request + 0xa0, the first 8 words */
    unsigned int kind, primary, width, height, pitch, source, x, y;
    unsigned int main_still, refused, plane_error, mapped, bank;
    unsigned int core, tcb, priority, order;
    unsigned int sample_rows, sample_pixels;
    unsigned int sample[XPP_STILL_TRACE_ROWS * XPP_STILL_TRACE_PIXELS];
};
extern struct xpp_still_trace xpp_still_trace;
extern volatile unsigned int xpp_still_trace_count;
#endif

/* ---- The effect arena: per-shot working memory for the passes. ----
 * XPP_EFFECT_ARENA_BYTES of scratch memory (a target header sizes it for the passes it links; the X-T20
 * reserves 338,688 bytes for HALATION, CLARITY and LIGHT LEAKS), followed by active passes'
 * private workspaces, each 64-byte aligned. The chain takes the single reservation before
 * the first begin() needing scratch or a workspace and returns it after the last end(),
 * so with those passes off no memory is held, and nothing is held between shots. xpp_effect_arena is
 * the base during a run and 0 otherwise. When the allocator refuses, every arena pass sits the shot out
 * (plane unchanged for them) and xpp_still_arena_failed counts it. The X-T20 REC path uses the fixed
 * cached block xpp_still_cached_arena and maintains its cache lines at both ends of the reservation,
 * because stock may take the range for its movie or media-decode work memory after the run. Its RAW
 * CONVERSION path leases an uncached, scoped graphics-pool extent instead, because stock's PLAY
 * decoder owns the block's range (and remaps it uncached). No device accesses either source while a
 * pass holds it.
 *
 * Layout: each pass that needs memory takes its part at XPP_ARENA_LOW or XPP_ARENA_HIGH, and the
 * pass asserts that its part fits (XPP_EFFECT_ARENA_SLICE). The X-T20's CLARITY analysis scratch
 * (LOW) is dead once its mask is blurred, before its rows stage; its shot (HIGH) lives from the
 * gather walk to the rows walk. HALATION gathers into LOW while CLARITY reads HIGH,
 * then reuses HIGH for its mask after CLARITY's rows finish. */
#ifndef XPP_HALATION_CELLS
#define XPP_HALATION_CELLS 41750u       /* 250 x 167: L 3:2 (6000 x 4000) at 24-pixel cells */
#endif
#ifndef XPP_HALATION_COLUMNS
#define XPP_HALATION_COLUMNS 384u
#endif
#define XPP_HALATION_PLANE_BYTES (((XPP_HALATION_CELLS + 31u) & ~31u) * 2u)
#ifndef XPP_ARENA_LOW
#define XPP_ARENA_LOW 0u
#endif
#ifndef XPP_ARENA_HIGH
#define XPP_ARENA_HIGH (2u * XPP_HALATION_PLANE_BYTES)
#endif
#ifndef XPP_ARENA_HIGH_END
#define XPP_ARENA_HIGH_END (4u * XPP_HALATION_PLANE_BYTES)
#endif
/* Halation's four planes, column sums and accumulators on a target that links it. */
#ifndef XPP_EFFECT_ARENA_BYTES
#define XPP_EFFECT_ARENA_BYTES (4u * XPP_HALATION_PLANE_BYTES + 3u * XPP_HALATION_COLUMNS * 4u)
#endif
#define XPP_EFFECT_ARENA_SLICE(bytes) _Static_assert((bytes) <= XPP_EFFECT_ARENA_BYTES, "effect arena slice fits")
extern unsigned char *xpp_effect_arena;
extern volatile unsigned int xpp_still_arena_bytes;     /* last request: shared scratch plus active private workspaces */
extern volatile unsigned int xpp_still_arena_last;      /* the last aligned base malloc granted (0: none) */
extern volatile unsigned int xpp_still_arena_failed;
#endif
