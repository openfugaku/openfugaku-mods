#ifndef X70_STILL_PASSES_H
#define X70_STILL_PASSES_H

#include <stdbool.h>
/* Passes over the developed plane of a still's primary JPEG encode (X70
 * 1.10), once per shot, in a defined order, before stock begins the
 * encode. This library owns the stock hooks (the begin handler slot and the
 * compression starts that arm it); mods register passes instead of hooking.
 *
 * Each kind-1 synchronized compression start arms one run, and the
 * primary's begin consumes it, so encoder retries never run the passes.
 * The plane is the rectangle image_warp reads, the primary's Resize source
 * at any scale: an even width, height and pitch up to the body's
 * still_plane_max_* target fields (X-E2S: 4896, 3264, 9888) and a 16-byte boundary (RAW+JPEG develops 16 bytes into a cache
 * line). RAW+JPEG begins the same request twice from one plane (the RAF's
 * 1920-wide preview, then the JPEG): the JPEG's encode runs the passes with
 * repeat set, so the chain changes the plane once per capture; the preview
 * carries the effects too. Passes run on the metadata task,
 * in ascending order, each to completion and leaving the plane clean in
 * memory; a pass that needs stricter alignment checks it. */
#include "media/metadata.h"
#include "../../include/fm_still_run_events.h"
#include "fm_still_exr2_plane.h"
#include "fm_still_exr2.h"
#include "../../include/fm_still_rows.h"

enum {
    FM_STILL_CAPTURE_PROCESSED = 1u,
    FM_STILL_CAPTURE_GRAIN = 2u,
    FM_STILL_CAPTURE_WITHHELD = 4u,
    FM_STILL_CAPTURE_ROUGHNESS_SHIFT = 8
};
/* The flags of the shot whose MakerNote is being written, where its passes ran
 * before it (X70); else 0. */
extern unsigned int FM_StillCaptureMakerFlags;

/* Asked when a shot's passes ran before its encode: a pass may set the bits
 * from FM_STILL_CAPTURE_ROUGHNESS_SHIFT up, to read back from
 * FM_StillCaptureMakerFlags while the shot's MakerNote is written. */
struct FM_StillCaptureNoteAsked { unsigned int *flags; };
FM_EVENT(FM_StillCaptureNoteAsked, FM_EVENT_TASK, "capture task locks", 0, 0);

/* Any callback state must survive a quarantined worker. The worker owns a
 * copy of the job and the caller must keep its context live until retirement. */
void FM_StillRunRowStage(const struct x70_still_plane *, const struct FM_StillRowJob *, struct x70_still_fused *);

/* Whether the registered pass will take part in the current picture. */
int FM_StillExr2PassActive(unsigned int order);
/* 1 when a pass is registered at `order` and its feature is not hidden (whatever its settings). */
int x70_still_pass_enabled(unsigned int order);

#define X70_STILL_PASSES_MAX 16
#define X70_STILL_TIMING_RING 12

/* Shot-time harness: the latest run's kernel-timer counts (3 MHz: 30,000 per
 * 10 ms tick; a count is 1/3 us) per pass, in pass order, and for the run as
 * a whole (the first cache maintenance and every pass), and every run's chain in a ring. 160 bytes of
 * X70_SHARED (the spill region is nearly full), readable by tests and bug
 * reports; the run also writes Log_Text lines ("still pass: order << 16 |
 * ms" per pass that took a millisecond or more, "still run: repeat << 31 |
 * width << 16 | ms"), so a camera shot's per-pass time is in the bug report's
 * fujimod-log.bin (lib/log/decode.py). */
struct x70_still_timing {
    unsigned int runs;                       /* runs recorded */
    unsigned int chain;                      /* counts: the first cache maintenance and every pass */
    unsigned int maintenance;                /* counts: that maintenance alone */
    /* passes run << 24 | timer direction << 20 (0 unknown, taken as the
     * emulator's countdown, 1 up as the camera, 2 down) | repeat << 16 |
     * window width (the plane's width is in the run's log line); ~0 before
     * the first run. */
    unsigned int shape;
    unsigned short order[X70_STILL_PASSES_MAX];
    unsigned int counts[X70_STILL_PASSES_MAX];
    /* Every run's chain counts, run n at [n % X70_STILL_TIMING_RING]: a batch of shots is read once. */
    unsigned int chains[X70_STILL_TIMING_RING];
};
extern struct x70_still_timing x70_still_timing;
/* The last runs' pass times, so an A/B batch compares passes shot by shot: run n at
 * [n % X70_STILL_TIMING_RING], pass slot i (x70_still_timing.order[i]) in units of
 * X70_STILL_TIMING_SHOT_COUNTS (0.5 ms), saturating at 0xffff (32 s). Zeroed, so it may spill: 384 bytes. */
#define X70_STILL_TIMING_SHOT_COUNTS 1500u
extern unsigned short x70_still_timing_shots[X70_STILL_TIMING_RING][X70_STILL_PASSES_MAX];
#define X70_STILL_TIMING_PASSES(shape) ((shape) >> 24)
#define X70_STILL_TIMING_DIRECTION(shape) ((shape) >> 20 & 15u)
#define X70_STILL_TIMING_REPEAT(shape) ((shape) >> 16 & 15u)
#define X70_STILL_TIMING_WINDOW_WIDTH(shape) ((shape) & 0xffffu)
/* Absolute counts (tick * 30,000 + the tick's elapsed part), with the
 * counter's direction detected on the first run. */
unsigned int x70_still_timer_counts(void);
#endif
