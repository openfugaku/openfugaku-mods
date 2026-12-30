/* Ordered passes over a still's primary plane, owning the stock begin and
 * start hooks film grain used. */
#include <string.h>
#include "x70mod.h"
#include "../include/fm_still_running.h"
#include "api.h"
#include "media/metadata.h"
#include "capture/frame/current_frame_processing_requests.h"
#include "ui/record/ui_input_settings.h"
#include "fm_capture_progress.h"
#include "fm_caches.h"
#include "../include/fm_still_plane_rows.h"
#include "x70_core1_caches.h"
#include "fm_log.h"
#include "x70_still_passes.h"
#include "still_capture.h"
#include "preview_retry.h"
#include "fm_jpeg_scale.h"
#include "stock.h"
#include "fm_picture_effects.h"
#include "fm_tasks.h"
#include "fm_look_order.h"
#include "fm_warp_window.h"
#include "gen/still_passes_exr2_target.generated.h"
#if FM_PICTURE_METADATA_NATIVE
#include "target/fm_picture_metadata_provider.h"
#endif

FM_EVENT_DEFINE(FM_StillReached);
FM_EVENT_DEFINE(FM_StillRunStarting);
FM_EVENT_DEFINE(FM_StillRunFinished);
FM_EVENT_DEFINE(FM_StillDevelopmentAsked);
FM_EVENT_DEFINE(FM_StillPictureWindowAsked);
FM_EVENT_DEFINE(FM_StillSavedWindowAsked);
FM_EVENT_DEFINE(FM_StillComposedAsked);
FM_EVENT_DEFINE(FM_StillEncodeReached);
FM_EVENT_DEFINE(FM_StillCaptureNoteAsked);

#if FM_CAPTURE_PROGRESS
FM_EVENT_DEFINE(FM_StillProgressed);

void FM_CaptureBoundaryReached(unsigned stage)
{
    FM_StillProgressed_emit(&(struct FM_StillProgressed){.phase = stage});
}

void FM_CapturePassProgress(unsigned order, enum FM_CapturePhase phase, unsigned value)
{
    FM_StillProgressed_emit(&(struct FM_StillProgressed){order, phase, value});
}
#endif

X70_SHARED volatile unsigned int FM_StillCaptureEncodingFlags;
unsigned int FM_StillCaptureMakerFlags;

extern const unsigned char metadata_request_states[];
void metadata_start_compression(unsigned int priority, struct metadata_request *request, void (*callback)(int));

/* The body's still-pass description (the target's still_* fields; lib/still-passes/exr2/workers/PORTING.md): the largest
 * primary plane the passes accept, and the uncached alias bit of its address. */
#define PLANE_WIDTH STILL_PASSES_EXR2_STILL_PLANE_MAX_WIDTH
#define PLANE_HEIGHT STILL_PASSES_EXR2_STILL_PLANE_MAX_HEIGHT
#define PLANE_PITCH STILL_PASSES_EXR2_STILL_PLANE_MAX_PITCH
#define UNCACHED_ALIAS STILL_PASSES_EXR2_UNCACHED_ALIAS

extern const FM_StillLink __start_fm_still_pass[], __stop_fm_still_pass[];
/* One pass per look: the build refuses two records at one order (still_pass_range, decomp/tools/mod.py). */
/* Every look but MATTE's: here its border is a canvas around the encoded picture (lib/picture-shape). */
_Static_assert(FM_LOOK_ORDERS - 1u <= X70_STILL_PASSES_MAX, "every look fits the chain");
static const void *settings[X70_STILL_PASSES_MAX];
static FM_StillExr2Done traversals[X70_STILL_PASSES_MAX];

static unsigned int pass_count(void)
{
    return __stop_fm_still_pass - __start_fm_still_pass;
}

#if FM_PICTURE_METADATA_NATIVE
void FM_StillSnapshotConversion(FM_PictureValues *metadata)
{
    for (const FM_StillLink *link = __start_fm_still_pass; link != __stop_fm_still_pass; ++link)
        if (link->feature->submitted)
            FM_PictureMetadata_latch(metadata, link->feature->owner, link->feature->submitted());
}

#endif

/* Starts are serialized by metadata_start_compression's semaphore; the
 * primary request is the same object every shot, so the guard counts. */
X70_SHARED volatile unsigned int x70_still_arms;
X70_SHARED unsigned int x70_still_runs;
X70_SHARED volatile unsigned int x70_still_passes_running;

/* The encoder's window: image_warp maps destination d to limit/2 + (d - (D - 1)/2) * scale/4096 << shift
 * source pixels, so it keeps the centered span of
 * ((D - 1) * scale/4096 + 1) << shift pixels on each axis. The window is that span rounded in to even
 * columns, so every pixel of it is saved; a span of the whole plane (or a packet without a destination)
 * is the plane. The digital teleconverter's 35 and 50 mm and native 16:9 and 1:1 are windows. */
X70_SHARED unsigned int x70_still_last_window[4];   /* x, y, width, height of the latest run, for tests */
X70_SHARED unsigned int x70_still_last_kept[4];     /* its kept pixels (FM_StillDescription.kept), for tests */

static void axis(unsigned int extent, unsigned int destination, unsigned int scale, unsigned int shift,
                 unsigned int *start, unsigned int *size)
{
    unsigned int span;
    *start = 0;
    *size = extent;
    if (!destination || !scale || shift > 3)
        return;
    span = (((destination - 1) * scale + 4095) / 4096 + 1) << shift;
    if (span >= extent)
        return;
    *start = (extent - span + 1) / 2;
    *size = span;
}

/* Window pixels per saved pixel: the larger axis scale, 4096 when the encoder keeps or reduces the window. */
static unsigned int enlargement_q12(const struct current_resize_packet *packet)
{
    unsigned int scale = packet->scale_x > packet->scale_y ? packet->scale_x : packet->scale_y;
    if (!packet->destination_width || !scale || packet->shift > 3)
        return 4096u;
    scale <<= packet->shift;
    return scale < 4096u ? scale : 4096u;
}

void FM_StillKeep(struct x70_still_plane *plane, struct FM_warp_span x, struct FM_warp_span y)
{
    unsigned int first = x.first < plane->window_x ? x.first : plane->window_x;
    unsigned int end = x.end > plane->window_x + plane->window_width ? x.end : plane->window_x + plane->window_width;
    unsigned int top = y.first < plane->window_y ? y.first : plane->window_y;
    unsigned int bottom = y.end > plane->window_y + plane->window_height ? y.end : plane->window_y + plane->window_height;
    /* Columns out to multiples of 32: lut3d keeps each 8-word span where the whole row puts it. */
    first &= ~31u;
    end = (end + 31u) & ~31u;
    if (end > plane->width)
        end = plane->width;
    plane->kept_x = first;
    plane->kept_width = (end - first) & ~1u;
    plane->kept_y = top;
    plane->kept_height = bottom - top;
}

void FM_StillKeepWhole(struct x70_still_plane *plane)
{
    plane->kept_x = plane->kept_y = 0;
    plane->kept_width = plane->width;
    plane->kept_height = plane->height;
}

/* What the encoder reads: the warp's linear samples of its destination, moved by the lens correction record the
 * packet carries (current_resize_distortion: RAW+JPEG development attaches it, X-E2S 1.11 XC35mmF2, #4031), with
 * one grid cell around them and the resampling filter's reach (fm_warp_window.h). */
static void kept_of(const struct current_resize_packet *packet, struct x70_still_plane *out)
{
    struct FM_warp_axis x = {0, packet->destination_width, packet->destination_width, packet->scale_x,
                             packet->shift, 2, out->width, packet->source_max_x};
    struct FM_warp_axis y = {0, packet->destination_height, packet->destination_height, packet->scale_y,
                             packet->shift, 1, out->height, packet->source_max_y};
    struct FM_warp_correction correction;
    const struct FM_warp_correction *lens = 0;
    if (!packet->destination_width || !packet->destination_height || !packet->scale_x || !packet->scale_y ||
        packet->shift > 3) {
        FM_StillKeepWhole(out);
        return;
    }
    if (packet->distortion) {
        FM_warp_correction_of_record(&correction, (const unsigned int *)packet->distortion);
        lens = &correction;
    }
    FM_StillKeep(out,
                 FM_warp_read_span(FM_warp_linear_span(&x), 0, lens, STILL_WARP_REACH(packet->scale_x, packet->shift),
                                   STILL_WARP_FOOTPRINT << packet->shift, out->width),
                 FM_warp_read_span(FM_warp_linear_span(&y), 1, lens, STILL_WARP_REACH(packet->scale_y, packet->shift),
                                   STILL_WARP_FOOTPRINT << packet->shift, out->height));
}

static void window_of(const struct current_resize_packet *packet, struct x70_still_plane *out)
{
    unsigned int x, w;
    axis(out->width, packet->destination_width, packet->scale_x, packet->shift, &x, &w);
    axis(out->height, packet->destination_height, packet->scale_y, packet->shift, &out->window_y,
         &out->window_height);
    /* In to even pixels: the first whole pair at or after x, the last that ends inside x + w. */
    out->window_x = (x + 1) & ~1u;
    out->window_width = ((x + w) & ~1u) - out->window_x;
    out->saved_scale_q12 = enlargement_q12(packet);
}

/* The rectangle image_warp reads for the primary still encode: the Resize
 * packet's source, at any scale. */
/* RAW CONVERSION develops through playback_display_convert_properties, then
 * starts its primary encode as an unsynchronized kind-1 request (X-E2S:
 * stream_dispatch_job's first start, after a kind-0 and a kind-2 start).
 * That request runs the passes once; it is armed apart from x70_still_arms,
 * so an arm its begin never consumes cannot carry over to a capture. */
#if !FM_PICTURE_METADATA_NATIVE
static volatile unsigned int conversion_pending;
static struct metadata_request *volatile converted_request;
#endif

/* The photograph in a canvas composed before this begin (MATTE's border): the passes draw on it alone. */
static bool composed_picture(unsigned int source, struct FM_StillComposedPicture *picture)
{
    bool answered = false;
    FM_StillComposedAsked_emit(&(struct FM_StillComposedAsked){.source = (const void *)source, .picture = picture,
                                                               .answered = &answered});
    return answered;
}

/* 1 with the plane, 0 when the request is not a primary still encode, -1 when
 * it is one whose source the passes cannot take (too large: logged). */
static int source_of(struct metadata_request *request, struct x70_still_plane *out, bool converted)
{
    const struct current_resize_packet *packet;
    unsigned int width, height, pitch, address;
    struct FM_StillComposedPicture picture;
    bool composed = false;
    if (!request || request->kind_0c != 1 || (request->synchronized_c0 != 1 && !converted))
        return 0;
    packet = (const struct current_resize_packet *)request->channel_a0.controls_3c;
    if (!converted && composed_picture(packet->source_address, &picture)) {
        address = (unsigned int)picture.pixels;
        width = picture.width;
        height = picture.height;
        pitch = picture.pitch;
        composed = true;
    } else if (converted) {
        /* No Resize: the encoder reads the channel's buffer whole, unpadded
         * (X-E2S emulator: 4896 x 3264 at pitch 9792 matched the converted
         * JPEG's luma within a level; a capture's channel buffer is its
         * Resize source too). */
        address = (unsigned int)request->channel_a0.buffer_08;
        width = request->channel_a0.width_00;
        height = request->channel_a0.height_04;
        pitch = width * 2;
    } else {
        address = packet->source_address;
        width = packet->source_width;
        height = packet->source_height;
        pitch = packet->source_half_stride * 2;
    }
    if (!width || (width & 1) || width > PLANE_WIDTH || !height || height > PLANE_HEIGHT ||
        pitch < width * 2 || pitch > PLANE_PITCH || address == 0 || (address & 15) != 0) {
        /* Every pass is skipped for this photo (a MATTE canvas wider than
         * the plane's pitch, a panorama): say so in the bug report's log. */
        FM_Log_text("still run: source refused, width << 16 | height", (width & 0xffffu) << 16 | (height & 0xffffu));
        return -1;
    }
    out->request = request;
    out->capture_flags = 0;
    out->metadata = 0;
    out->stage = 0;
    out->address = address;
    out->width = width;
    out->height = height;
    out->pitch = pitch;
    /* A composed picture is saved whole, at the canvas's unit scale. */
    if (converted || composed) {
        out->window_x = out->window_y = 0;
        out->window_width = width;
        out->window_height = height;
        out->saved_scale_q12 = 4096u;
        FM_StillKeepWhole(out);
    } else {
        window_of(packet, out);
        kept_of(packet, out);
    }
    return 1;
}

/* The RAF's preview keeps the whole 3:2 plane, but its passes draw the
 * picture the JPEG saves too, which every other aspect ratio crops: a date
 * stamp or film border laid out in the whole plane falls outside that crop. */
static void picture_window(struct x70_still_plane *plane)
{
    FM_StillRect saved = {0};
    bool answered = false;
    FM_StillPictureWindowAsked_emit(&(struct FM_StillPictureWindowAsked){
        .width = plane->width, .height = plane->height, .saved = &saved, .answered = &answered});
    if (!answered)
        return;
    const uint32_t end = (saved.x + saved.width) & ~1u;
    plane->window_x = (saved.x + 1) & ~1u;
    plane->window_width = end - plane->window_x;
    plane->window_y = saved.y;
    plane->window_height = saved.height;
}

/* RAW+JPEG encodes one capture's plane twice through the same request:
 * first the RAF's preview, 1920 pixels wide (no JPEG IMAGE SIZE is: L 4896,
 * M 3456, S 2496), then the JPEG, whose source lies inside the
 * preview's. The preview runs the passes and records
 * its source; the next encode that is not a preview, in RAW+JPEG (IMAGE
 * QUALITY's ccd_raw 2), runs them with repeat set when its source lies inside
 * that one, and consumes the record. Every RAW+JPEG capture begins with its
 * preview, which replaces the record, so a preview whose JPEG never came
 * (RAW only, a failed write) cannot mark a later capture. No timeout: the
 * JPEG's begin follows the preview's after the whole chain, the preview's
 * encode and the RAF; the 3 s limit this had was reached on the camera with
 * several effects on, and the JPEG ran the chain a second time (NEGATIVE
 * inverted back to a washed-out positive). No pixels are read. */
#define RAF_PREVIEW_WIDTH STILL_PASSES_EXR2_STILL_RAF_PREVIEW_WIDTH
/* The table override runs after stock records its proposed scale. Match
 * that history to the tables actually uploaded so the next calculation
 * starts from the right scale. Only shorten the extended sequence once
 * the last fallback is actually being submitted. */
static void preview_scale(const struct FM_JpegScaleProposed *proposed)
{
    struct metadata_request *request = proposed->request;
    unsigned int index = request->index_08;
    if (request->channel_a0.width_00 != RAF_PREVIEW_WIDTH)
        return;
    int fallback = FM_PreviewRetryScale(&request->attempts_04, index, *proposed->scale);
    if (!fallback)
        return;
    request->history_20[index].value = fallback;
    *proposed->scale = fallback;
}
FM_ON(FM_JpegScaleProposed, preview_scale);

#define RAW_JPEG 2                          /* ui_input_settings.ccd_raw: 0 JPEG, 1 RAW, 2 RAW+JPEG */
/* An int of ui_input_settings at a still-pass target's byte offset (its still_*_offset fields). */
#define UI_INPUT_INT(offset) (*(const int *)((const char *)&ui_input_settings + (offset)))
extern volatile unsigned int diagnostic_trace_tick_register;
static struct { unsigned int start, end, tick, valid; bool withheld; } preview;
/* 10 ms ticks from the preview's begin to the next non-preview begin (the latest; 0 without a record), for
 * tests and bug reports. */
X70_SHARED unsigned int x70_still_preview_age;

/* Shot-time harness (x70_still_passes.h): kernel-timer counts per pass and
 * for the run. The timer is lib/grain's: a counter at
 * 0xfff91000 reloading every 30,000 counts (3 MHz) under the 10 ms tick,
 * counting up on the camera and down in the emulator, so the direction is
 * detected on first use with one bounded probe per run: two reads 600
 * spins apart (at least a microsecond, three counts) within one tick. Until a probe succeeds (a fixture whose timer
 * never moves) the emulator's countdown is assumed. */
extern volatile unsigned int kernel_timer_current;
#define TIMER_RELOAD STILL_PASSES_EXR2_STILL_TIMER_RELOAD
/* shape starts at ~0 (no run yet); the nonzero initializer also keeps this
 * shared section in the loaded image, out of the nearly full spill region
 * (decomp/mods/README.md "spill_regions"). */
X70_SHARED struct x70_still_timing x70_still_timing = {0, 0, 0, ~0u, {0}, {0}, {0}};
X70_SHARED unsigned short x70_still_timing_shots[X70_STILL_TIMING_RING][X70_STILL_PASSES_MAX];

static unsigned int timer_direction;                    /* 0 unknown, 1 up, 2 down */

static void detect_timer_direction(void)
{
    unsigned int spin, first, second, tick = diagnostic_trace_tick_register;
    first = kernel_timer_current;
    for (spin = 0; spin < 600; ++spin)
        __asm__ volatile("" ::: "memory");
    second = kernel_timer_current;
    if (diagnostic_trace_tick_register == tick && second != first)
        timer_direction = second > first ? 1u : 2u;
}

static unsigned int ms(unsigned int counts)
{
    return counts / 3000u < 0xffffu ? counts / 3000u : 0xffffu;
}

/* Only word-aligned stock pictures can be offered to the row workers. */
#define FUSABLE(p) (!((p)->address & 3) && !((p)->pitch & 3) && !((p)->width & 1) && (p)->pitch <= PLANE_PITCH)
X70_SHARED unsigned int x70_still_fused_members, x70_still_fused_status, x70_still_fused_runs;

int FM_StillExr2PassActive(unsigned int order)
{
    for (unsigned int slot = 0; slot < pass_count(); ++slot)
        if (__start_fm_still_pass[slot].order == order)
            return settings[slot] && FM_StillVisible(__start_fm_still_pass[slot].feature);
    return 0;
}

int x70_still_pass_enabled(unsigned int order)
{
    for (unsigned int slot = 0; slot < pass_count(); ++slot)
        if (__start_fm_still_pass[slot].order == order)
            return FM_StillVisible(__start_fm_still_pass[slot].feature);
    return 0;
}

bool FM_StillExr2Traversal(uint32_t order, struct x70_still_fused *out)
{
    for (unsigned int slot = 0; slot < pass_count(); ++slot)
        if (__start_fm_still_pass[slot].order == order) {
            *out = traversals[slot].traversal;
            return traversals[slot].applied;
        }
    return false;
}

unsigned int x70_still_timer_counts(void)
{
    unsigned int before = diagnostic_trace_tick_register, timer = kernel_timer_current;
    unsigned int after = diagnostic_trace_tick_register;
    if (before != after)
        timer = kernel_timer_current;
    return after * TIMER_RELOAD + (timer_direction == 1u ? timer : TIMER_RELOAD - timer);
}

/* A conversion's development delivers its JPEG's pixels: image_warp's mapping (window_of) at unit
 * scale, the only one a conversion has (stock RAW CONVERSION has no IMAGE SIZE row:
 * UI_SETP_RAW_DEV_*), already applied. Truncating toward zero, it repeats element D/2 - 1 of
 * each axis at D/2 and drops the last, for rows, luma and Cb/Cr pairs alike. A shot's passes
 * run before the mapping, and the pair stages (block 34, the film table, COLOR CHROME) read a
 * Y0 Y1 Cb Cr word whole, so a conversion's passes run on the plane the mapping came from:
 * undone before them, redone after. The dropped row, column and pair keep their neighbors. */
static unsigned char *luma(unsigned char *row, unsigned int pixel)
{
    return row + (pixel / 2u) * 4u + (pixel & 1u);
}

/* An odd axis maps to itself. On an even axis only the second half moves,
 * by one position. With an odd pair count, that leaves all chroma in place. */
static void warp_luma(unsigned char *row, unsigned int width, int undo)
{
    unsigned int middle = width / 2u;
    for (unsigned int offset = 0; offset < middle; ++offset) {
        unsigned int pixel = undo ? middle + offset : width - 1u - offset;
        unsigned char *left = luma(row, pixel - 1), *right = luma(row, pixel);
        if (undo)
            *left = *right;
        else
            *right = *left;
    }
}

/* With an even pair count n the luma step (pixel n) and the Cb/Cr step (pair n/2) start the same word m = n/2;
 * from there a warped word k holds Y1 of word k - 1, Y0 of word k and Cb/Cr of word k - 1 (Y0 Y1 Cb Cr, little
 * endian), so each moving word is one word operation, not one per element (about 1G instructions per 4896-wide
 * conversion, past a menu frame's budget). */
static void warp_row(unsigned char *row, unsigned int width, int undo)
{
    unsigned int *w = (unsigned int *)row, n = width / 2, m = n / 2, k;
    if (n & 1) {
        warp_luma(row, width, undo);
        return;
    }
    if (undo) {
        w[m - 1] = (w[m - 1] & 0xff) | (w[m] << 8 & 0xff00) | (w[m] & ~0xffffu);
        for (k = m; k != n - 1; ++k)
            w[k] = (w[k] >> 8 & 0xff) | (w[k + 1] << 8 & 0xff00) | (w[k + 1] & ~0xffffu);
        w[n - 1] = (w[n - 1] >> 8 & 0xff) | (w[n - 1] & ~0xffu);
    } else {
        for (k = n - 1; k >= m; --k)
            w[k] = (w[k - 1] >> 8 & 0xff) | (w[k] << 8 & 0xff00) | (w[k - 1] & ~0xffffu);
    }
}

static void warp_plane(const struct x70_still_plane *plane, int undo)
{
    unsigned char *base = (unsigned char *)(plane->address & ~UNCACHED_ALIAS);
    unsigned int height = plane->height;
    if (!(height & 1u)) {
        unsigned int half = height / 2u;
        size_t bytes = plane->width * 2u;
        for (unsigned int offset = 0; offset < half; ++offset) {
            unsigned int y = undo ? half + offset : height - 1u - offset;
            unsigned char *row = base + (y - 1u) * plane->pitch;
            if (undo)
                memcpy(row, row + plane->pitch, bytes);
            else
                memcpy(row + plane->pitch, row, bytes);
        }
    }
    for (unsigned int y = 0; y < height; ++y)
        warp_row(base + y * plane->pitch, plane->width, undo);
    FM_StillPlaneRows_transfer(base, height, plane->pitch, FM_CACHES_CLEAN_INVALIDATE);
}

static bool run_passes(const struct x70_still_plane *plane, int converted)
{
    unsigned int i, t0, t1, t2;
    const unsigned int count = pass_count();
    const FM_StillLink *entries = __start_fm_still_pass;
    bool usable = true;
    FM_StillShot shot = {
        .picture_id = plane->address & ~UNCACHED_ALIAS,
        .origin = converted ? FM_STILL_RAW_CONVERSION : FM_STILL_CAPTURE,
        .output = !converted && UI_INPUT_INT(STILL_PASSES_EXR2_STILL_CCD_RAW_OFFSET) == 1 ?
            FM_STILL_RAW_ONLY : FM_STILL_JPEG,
        .drive = !converted && UI_INPUT_INT(STILL_PASSES_EXR2_STILL_CONT_MODE_OFFSET) ? FM_STILL_CONTINUOUS : FM_STILL_SINGLE,
        .encoded_again = plane->repeat != 0,
        .source = plane,
    };
    if (!converted && !shot.encoded_again)
        FM_StillReached_emit(&(struct FM_StillReached){(const void *)plane->address, NULL, 0, 0, 0});
    FM_StillDevelopmentAsked_emit(&(struct FM_StillDevelopmentAsked){plane->stage, &shot});
    const struct FM_StillRunStarting starting = {
        (const void *)plane->address, plane->width, shot.encoded_again};
    FM_StillRunStarting_emit(&starting);
    const bool series = !converted && FM_PictureEffects_inSeries();
    for (i = 0; i < count; ++i) {
        const FM_StillFeature *feature = entries[i].feature;
        settings[i] = feature->latch(&shot);
        if (series && feature->combined)
            settings[i] = NULL;
#if FM_PICTURE_METADATA_NATIVE
        if (plane->metadata)
            FM_PictureMetadata_latch(plane->metadata, feature->owner, settings[i]);
#endif
    }
    ++x70_still_runs;
    if (!timer_direction)
        detect_timer_direction();
    /* The capture worker running the passes shares its priority with the
     * record dispatcher: deferred, the dispatcher drains its queue while the
     * passes compute instead of after them. */
    FM_TaskStanding standing;
    const bool deferred = FM_Tasks_defer(&standing);
    t0 = x70_still_timer_counts();
    if (!plane->repeat) FM_CaptureBoundaryReached(FM_CAPTURE_INITIAL_CACHE);
    /* Drop stale lines from the previous DMA owner before a pass reads them,
     * and publish FujiMod's own memory (lib/core1-caches), by line: never a
     * stock line. Each pass publishes its writes before returning. */
    FM_Core1Caches_drop();
    FM_StillPlaneRows_transfer((void *)(plane->address & ~UNCACHED_ALIAS), plane->height, plane->pitch,
                               FM_CACHES_CLEAN_INVALIDATE);
    if (converted)
        warp_plane(plane, 1);
    t1 = x70_still_timer_counts();
    x70_still_last_window[0] = plane->window_x;
    x70_still_last_window[1] = plane->window_y;
    x70_still_last_window[2] = plane->window_width;
    x70_still_last_window[3] = plane->window_height;
    x70_still_last_kept[0] = plane->kept_x;
    x70_still_last_kept[1] = plane->kept_y;
    x70_still_last_kept[2] = plane->kept_width;
    x70_still_last_kept[3] = plane->kept_height;
    x70_still_timing.maintenance = t1 - t0;
    x70_still_timing.shape = count << 24 | timer_direction << 20 | plane->repeat << 16 |
                             (plane->window_width & 0xffffu);
    x70_still_passes_running = 1;
    __asm__ volatile("dmb" ::: "memory");
    x70_still_fused_members = 0;
    x70_still_fused_status = 3;
    if (!plane->repeat) FM_CaptureBoundaryReached(FM_CAPTURE_DISPATCH);
    bool use_workers = FUSABLE(plane) && !plane->repeat;
    for (i = 0; i < count; ++i) {
        traversals[i] = (FM_StillExr2Done){0};
        if (usable && FM_StillVisible(entries[i].feature)) {
            FM_StillExr2Done done;
            shot.settings = settings[i];
            usable = FM_StillExr2Run(&(FM_StillExr2Offer){
                .feature = entries[i].feature, .plane = plane, .shot = &shot,
                .use_workers = use_workers, .uncached_alias = UNCACHED_ALIAS,
            }, &done);
            traversals[i] = done;
            if (done.fused && done.traversal.status != 3) {
                x70_still_fused_members |= 1u << i;
                x70_still_fused_status = done.traversal.status;
                ++x70_still_fused_runs;
            }
        }
        t2 = x70_still_timer_counts();
        x70_still_timing.order[i] = (unsigned short)entries[i].order;
        x70_still_timing.counts[i] = t2 - t1;
        {
            unsigned int units = (t2 - t1 + X70_STILL_TIMING_SHOT_COUNTS / 2u) / X70_STILL_TIMING_SHOT_COUNTS;
            x70_still_timing_shots[x70_still_timing.runs % X70_STILL_TIMING_RING][i] =
                (unsigned short)(units > 0xffffu ? 0xffffu : units);
        }
        t1 = t2;
    }
    __asm__ volatile("dmb" ::: "memory");
    if (!plane->repeat) FM_CaptureBoundaryReached(FM_CAPTURE_CHAIN_DONE);
    x70_still_passes_running = 0;
    if (converted && usable)
        warp_plane(plane, 0);
    if (deferred)
        FM_Tasks_endDefer(&standing);
    x70_still_timing.chain = t1 - t0;
    x70_still_timing.chains[x70_still_timing.runs % X70_STILL_TIMING_RING] = t1 - t0;
    ++x70_still_timing.runs;
    {
        const struct FM_StillRunFinished finished = {
            (const void *)plane->address, x70_still_runs, shot.encoded_again, usable, shot.drive == FM_STILL_CONTINUOUS};
        FM_StillRunFinished_emit(&finished);
    }
    /* One text line per pass that took a millisecond or more and one per
     * run that did (an OFF pass returns in microseconds; a run of OFF
     * passes logs nothing), for the bug report's log: value = order << 16
     * | ms (3,000 counts per ms; saturates at 65 s). */
    for (i = 0; i < count; ++i)
        if (x70_still_timing.counts[i] >= 3000u)
            FM_Log_text("still pass: order << 16 | ms", entries[i].order << 16 | ms(x70_still_timing.counts[i]));
    if (x70_still_timing.chain >= 3000u)
        FM_Log_text("still run: repeat << 31 | width << 16 | ms",
                     plane->repeat << 31 | (plane->width & 0x7fffu) << 16 | ms(x70_still_timing.chain));
    return usable;
}

int FM_StillApplyBeforeResize(const struct x70_still_plane *plane)
{
    return !pass_count() || run_passes(plane, 0);
}

void x70_still_begin(struct metadata_async_event *event)
{
    struct x70_still_plane plane;
    struct metadata_request *request = event->state_1c->request_28;
#if FM_PICTURE_METADATA_NATIVE
    bool converted = FM_StillCaptureIsConversion(request);
#else
    bool converted = request && request == converted_request;
#endif
    int source = x70_still_arms || converted ? source_of(request, &plane, converted) : 0;
    /* A primary the passes refuse still consumes its arm: one left over
     * would run the passes again on a later encoder retry. */
    if (source < 0 && !converted)
        --x70_still_arms;
    if (source > 0) {
        unsigned int start = plane.address & ~UNCACHED_ALIAS;
        unsigned int end = start + (plane.height - 1) * plane.pitch + plane.width * 2;
        unsigned int now = diagnostic_trace_tick_register;
        bool repeat_withheld = false;
        unsigned int applied = converted ? 0 : FM_StillCaptureEncodingFlags;
        if (!converted)
            --x70_still_arms;
#if !FM_PICTURE_METADATA_NATIVE
        else
            converted_request = 0;
#endif
        if (plane.request->channel_a0.width_00 == RAF_PREVIEW_WIDTH) {
            if (plane.request->attempts_04 > 0 && plane.request->attempts_04 < FM_PREVIEW_EXTENDED_ATTEMPTS)
                plane.request->attempts_04 = FM_PREVIEW_EXTENDED_ATTEMPTS;
            plane.repeat = 0;
            /* The JPEG's own packet (and its lens correction) is not known yet; it repeats on this plane. */
            FM_StillKeepWhole(&plane);
            picture_window(&plane);
            preview.start = start;
            preview.end = end;
            preview.tick = now;
            preview.valid = 1;
            preview.withheld = false;
        } else {
            x70_still_preview_age = preview.valid ? now - preview.tick : 0;
            plane.repeat = preview.valid && UI_INPUT_INT(STILL_PASSES_EXR2_STILL_CCD_RAW_OFFSET) == RAW_JPEG &&
                           start >= preview.start && end <= preview.end;
            repeat_withheld = plane.repeat && preview.withheld;
            preview.valid = 0;
        }
        if ((applied & FM_STILL_CAPTURE_WITHHELD) || repeat_withheld) {
#if FM_PICTURE_METADATA_NATIVE
            if (converted)
                FM_StillCaptureFinishConversion(request);
#endif
            FM_StillRejectEncode(event);
            return;
        }
        if (applied) {
            /* Keep the RAW+JPEG repeat diagnostics. Its passes do no pixel
             * work and grain's size bound comes from the early run. */
            if (plane.repeat) {
                plane.request = 0;
                run_passes(&plane, 0);
            }
            if (applied & FM_STILL_CAPTURE_GRAIN)
                FM_StillEncodeReached_emit(&(struct FM_StillEncodeReached){request, FM_LOOK_TEXTURE});
        } else if (!run_passes(&plane, converted)) {
#if FM_PICTURE_METADATA_NATIVE
            if (converted)
                FM_StillCaptureFinishConversion(request);
#endif
            if (preview.valid)
                preview.withheld = true;
            FM_StillRejectEncode(event);
            return;
        }
    }
    metadata_begin_compression(event);
}
FM_HOOK_WORD((unsigned int)&metadata_request_states + 0x1c,
              (unsigned int)&x70_still_begin, (unsigned int)&metadata_begin_compression, FM_PHASE_OVERLAYS);

void app_fill_bytes(void *destination, unsigned int value, unsigned int size);
void x70_still_convert_properties_clear(void *destination, unsigned int value, unsigned int size)
{
#if FM_PICTURE_METADATA_NATIVE
    FM_StillCaptureStartConversion();
#else
    conversion_pending = 1;
#endif
    app_fill_bytes(destination, value, size);
}
FM_HOOK_CALL(playback_display_convert_properties, app_fill_bytes, 1, x70_still_convert_properties_clear);

static void arm(struct metadata_request *request)
{
    if (request->kind_0c != 1)
        return;
    if (request->synchronized_c0 == 1)
        ++x70_still_arms;
#if !FM_PICTURE_METADATA_NATIVE
    else if (conversion_pending) {
        conversion_pending = 0;
        converted_request = request;
    }
#endif
}
void x70_still_start_primary_completed(unsigned int priority, struct metadata_request *request, void (*callback)(int))
{ arm(request); metadata_start_compression(priority, request, callback); }
FM_HOOK_CALL(image_primary_completed, metadata_start_compression, 1, x70_still_start_primary_completed);
void x70_still_start_stream_primary(unsigned int priority, struct metadata_request *request, void (*callback)(int))
{ arm(request); metadata_start_compression(priority, request, callback); }
FM_HOOK_CALL(stream_dispatch_job, metadata_start_compression, 1, x70_still_start_stream_primary);
void x70_still_start_stream_secondary(unsigned int priority, struct metadata_request *request, void (*callback)(int))
{ arm(request); metadata_start_compression(priority, request, callback); }
FM_HOOK_CALL(stream_dispatch_job, metadata_start_compression, 2, x70_still_start_stream_secondary);
void x70_still_start_stream_default(unsigned int priority, struct metadata_request *request, void (*callback)(int))
{ arm(request); metadata_start_compression(priority, request, callback); }
FM_HOOK_CALL(stream_dispatch_job, metadata_start_compression, 3, x70_still_start_stream_default);
