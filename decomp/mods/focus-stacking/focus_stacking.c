/* Focus stacking in playback: RESIZE on any shot of a series (MakerNote tag 0x1f06, SERIES) takes the whole unbroken run
 * of marked shots, enlarges the nearer ones to match the farthest (the last), and turns and shifts any that moved, mixes
 * each in where it is sharper and saves
 * the result at full size under the next file number. A failed stack saves nothing; a photo of no series is left to
 * stock RESIZE. While one shot is compared with
 * the stack, a second task reads and decodes the next one, and core 1 samples it for the scale fit. */
#include "fm_event.h"
#include "fm_cardio_events.h"
#include "fm_core_rows.h"
#include "fm_focus_align.h"
#include "fm_focus_merge.h"
#include "fm_image_combination.h"
#include "fm_image_scale.h"
#include "fm_jpeg_tags.h"
#include "fm_picture_effects.h"
#include "fm_playback_edit.h"
#include "fm_still_passes.h" /* its MakerNote tag marks series shots; its passes draw the effects on the stack */
#include "fm_power_hold.h"
#include "fm_tasks.h"
#include "fm_tasks_lifetime.h"
#include "focus_stacking.h"
#include "x70_menu.h"
#include "fm_input.h"
#include "fm_cardio.h"
#include "fm_caches.h"
#include "x70_timer_clock.h"
#include <stdint.h>
#include <string.h>
#include "fm_stack_budget.h"

#define NUMBER_END 8u /* of DSCF0001.JPG */
#define FILE_BYTES (24u << 20) /* a 24 MP FINE photo is up to about 20 MB */
#define BLEND_BANDS 2u
#define BLEND_MS 1000u
#define SCALE_MS 2000u
#define CARD_MS 10000u
#define CARD_STEP_MS 50u
#define WARP_PIXELS 0.25f /* turned or shifted by less at every corner: the resize engine's scale alone */
#define MOST_BORDER 256u  /* pixels at a side of a warped shot that come from the stack */
#define SCALED_BORDER 4u  /* pixels the enlarged picture's filter may have made up */
#define STACK_BYTES 8192 /* a plain number: FM_STACK_TASK below writes it into the object for the build's stack check */
#define DATE_TIME 0x132u
#define DATE_TIME_ORIGINAL 0x9003u
#define DATE_BYTES 20u
#define FETCH_STACK_BYTES 2048
#define HEADER_BYTES 0x10400u /* the Exif segment, which holds the MakerNote, and the start of the next */
#define MOST_SHOTS 100u

enum { NOT_RUN, RUNNING, STACKED, NO_MEMORY, READ_FAILED, DECODE_FAILED, MOVED, SCALE_FAILED, BLEND_FAILED, CORE1_STALLED,
       EFFECTS_DRAWN, EFFECTS_FAILED, NO_SERIES, CANCELED };
/* Parts of the stacking task's time, and ALL of it: waiting for the next shot, and in MAPS also the farthest shot's own. */
enum { WAIT, FIT, SCALE, MAPS, MIX, EFFECTS, ALL, PARTS };
/* For USB readback. */
struct focus_stacking_status {
    unsigned int result, shots, mixed;
    int storage;        /* status of the last file read */
    unsigned int scale; /* of the last shot, of 4096 */
    float shift_x, shift_y;
    unsigned int counts[PARTS]; /* 3 MHz, over all shots */
    struct FM_CoreRowsCounts rows;
    float turn;  /* radians, of the last shot against its neighbor, as the shift */
    float moved; /* pixels the last shot was warped by at its corners, besides its scale; 0 for the resize engine */
    unsigned int skipped;   /* shots left out because they could not be aligned */
    unsigned int unaligned; /* shots mixed in as they are, because none could be aligned */
    unsigned int pad[3];    /* to whole cache lines: publish cleans it */
};
/* FM_CROSS_CORE */
struct focus_stacking_status focus_stacking_status __attribute__((aligned(32)));
_Static_assert(sizeof(struct focus_stacking_status) % 32u == 0, "the status owns whole cache lines");
/* Scale's own parts, 3 MHz over all shots, for USB readback: the resize engine, the planes' claims, the row shear, the
 * column shear (each with its core-1 hand-over), the planes' release and the border fill. */
enum { SCALE_ENGINE, SCALE_CLAIM, SCALE_ROWS, SCALE_COLUMNS, SCALE_RELEASE, SCALE_BORDER, SCALE_PARTS };
/* FM_CROSS_CORE: padded to whole cache lines, which publish cleans */
unsigned int FocusStacking_scaleCounts[(SCALE_PARTS + 7u) & ~7u] __attribute__((aligned(32)));

/* USB reads the status from memory, not from CPU0's cache: it is cleaned there after each shot, and a finished result is
 * stored only once everything else is (kit 148 W and A1 read STACKED with every count still 0). */
static void publish(void)
{
    FM_Caches_transfer(&focus_stacking_status, sizeof focus_stacking_status, FM_CACHES_CLEAN, FM_CACHES_NONE);
    FM_Caches_transfer(FocusStacking_scaleCounts, sizeof FocusStacking_scaleCounts, FM_CACHES_CLEAN, FM_CACHES_NONE);
}

/* Where everything lies in the memory playback-edit lends, each part at a cache line. `shot` is decoded, `scaled` its
 * enlarged copy. */
struct layout {
    struct FM_CardioJob *job;
    unsigned char *file, *shot, *scaled, *mask, *workspace, *samples;
    uint32_t *preview;
    unsigned int plane_bytes, mask_pitch, mask_bytes, workspace_bytes, sample_bytes;
};

/* The effects over a photo (fm_picture_effects.h). */
struct effects {
    unsigned int settings;
    struct FM_PictureEffectsTime taken;
};

static FM_TaskId task, fetch_task;
static unsigned char stack[STACK_BYTES] __attribute__((aligned(8))), fetch_stack[FETCH_STACK_BYTES] __attribute__((aligned(8)));
static struct FM_PlaybackEditPicture stacked;
static struct FM_PlaybackEditMemory memory;
static struct FM_PlaybackEditFile shown, farthest;
static unsigned int farthest_decoded; /* the shown photo is the farthest: RESIZE has decoded it */
static FM_TaskId *volatile reading; /* waits for the card job */
static volatile unsigned int working, canceled, automatic_run;
static volatile unsigned int shot_part; /* the steps of the shot being mixed in that are done, of FOCUS_STACKING_SHOT_PARTS */
static unsigned int most_shots; /* MOST_SHOTS, or the shots of the series an automatic run follows */
/* The shot being fetched; `busy` is the fetch task's until it clears it. */
static struct {
    const struct layout *layout;
    unsigned int number, ahead, result; /* shots before the farthest one; the caller goes on with the shot before it */
    unsigned int slot;                  /* of the two places for samples, the one the last aligned shot does not hold */
    volatile unsigned int busy;
    struct effects effects; /* of the shot */
} fetch;

static unsigned int now(void) /* 3 MHz counts */
{
    struct timer_clock_sample sample;
    return x70_timer_clock_read(&sample) ? 0 : sample.timestamp;
}

/* Adds the time since `*since` to a part, and restarts it. */
static void spent(unsigned int part, unsigned int *since)
{
    unsigned int end = now();
    focus_stacking_status.counts[part] += end - *since;
    *since = end;
}

static void scale_spent(unsigned int part, unsigned int *since)
{
    unsigned int end = now();
    FocusStacking_scaleCounts[part] += end - *since;
    *since = end;
}

/* The photo `step` numbers after `from` (before it when negative), in the same folder; 0 outside 0001 to 9999. */
static int name_at(const struct FM_PlaybackEditFile *from, int step, struct FM_PlaybackEditFile *file)
{
    unsigned int i, number = 0;
    *file = *from;
    for (i = NUMBER_END - 4u; i < NUMBER_END; ++i)
        number = number * 10u + ((unsigned int)file->name[i] - '0');
    number += (unsigned int)step;
    if (number - 1u > 9998u)
        return 0;
    for (i = NUMBER_END; i > NUMBER_END - 4u; --i, number /= 10u)
        file->name[i - 1u] = (char)('0' + number % 10u);
    return 1;
}

/* The photo `back` numbers before the farthest one. */
static int name_before(unsigned int back, struct FM_PlaybackEditFile *file)
{
    return name_at(&farthest, -(int)back, file);
}

/* The scale fit takes widths in steps of 32: it reads the middle of a wider picture, whose center is the picture's own. */
static unsigned int sampled_width(void)
{
    return stacked.width & ~31u;
}

/* Its height goes in steps of 16. */
static unsigned int sampled_height(void)
{
    return stacked.height & ~15u;
}

static const unsigned char *sampled(const unsigned char *pixels)
{
    return pixels + (stacked.width - sampled_width()) / 2u * 2u + (stacked.height - sampled_height()) / 2u * stacked.stride * 2u;
}

/* Returns 0 when the memory is too small for this picture. */
static int lay_out(struct layout *l)
{
    unsigned char *next = (unsigned char *)(((unsigned int)memory.start + 31u) & ~31u);
    l->plane_bytes = stacked.stride * stacked.height * 2u;
    l->mask_pitch = (stacked.width / FM_FOCUS_MERGE_MASK + 32u) & ~31u;
    l->mask_bytes = l->mask_pitch * (stacked.height / FM_FOCUS_MERGE_MASK + 2u);
    l->workspace_bytes = (FM_FocusMerge_bytes(stacked.width, stacked.height) + 31u) & ~31u;
    l->sample_bytes = (FM_FocusAlign_bytes(sampled_width(), sampled_height()) + 31u) & ~31u;
    /* Every part starts and ends on a cache line, so claiming or cleaning one never reaches its neighbor. */
    if (!l->workspace_bytes || !l->sample_bytes || stacked.stride != stacked.width || l->plane_bytes % 32u)
        return 0;
    l->job = (struct FM_CardioJob *)next, next += 1024;
    l->file = next, next += FILE_BYTES;
    next += FM_FOCUS_ALIGN_RING_BYTES; /* the shears' ring beside each plane, outside the two */
    l->shot = next, next += l->plane_bytes;
    l->scaled = next, next += l->plane_bytes;
    next += FM_FOCUS_ALIGN_RING_BYTES;
    l->mask = next, next += l->mask_bytes;
    l->workspace = next, next += l->workspace_bytes;
    l->samples = next, next += 2u * l->sample_bytes;
    l->preview = (uint32_t *)next, next += FOCUS_STACKING_PREVIEW_WIDTH * FOCUS_STACKING_PREVIEW_HEIGHT * 4u;
    return (unsigned int)(next - memory.start) <= memory.bytes;
}

static void job_ended(const struct FM_CardJobCompleted *completed)
{
    FM_TaskId *on = reading; /* cleared by the task it names */
    (void)completed;
    if (on)
        (void)FM_Tasks_wake(*on);
}
FM_ON(FM_CardJobCompleted, job_ended);

static uint32_t clamped(int value)
{
    return value < 0 ? 0u : value > 255 ? 255u : (uint32_t)value;
}

/* The stack so far, reduced to the preview: each pixel from two rows of a pair of pixels, as straight-alpha R,G,B,A
 * words. */
static void draw_preview(const struct layout *l)
{
    const unsigned int pitch = stacked.stride * 2u;
    unsigned int x, y;
    for (y = 0; y < FOCUS_STACKING_PREVIEW_HEIGHT; ++y) {
        const unsigned char *row = stacked.pixels + (y * 2u + 1u) * stacked.height / (FOCUS_STACKING_PREVIEW_HEIGHT * 2u) * pitch;
        uint32_t *out = l->preview + y * FOCUS_STACKING_PREVIEW_WIDTH;
        for (x = 0; x < FOCUS_STACKING_PREVIEW_WIDTH; ++x) {
            const unsigned char *at = row + ((x * 2u + 1u) * stacked.width / (FOCUS_STACKING_PREVIEW_WIDTH * 2u) & ~1u) * 2u;
            const int luma = (at[0] + at[1] + at[pitch] + at[pitch + 1] + 2) >> 2;
            const int cb = ((at[2] + at[pitch + 2] + 1) >> 1) - 128, cr = ((at[3] + at[pitch + 3] + 1) >> 1) - 128;
            out[x] = clamped(luma + (359 * cr >> 8)) << 24 | clamped(luma - ((88 * cb + 183 * cr) >> 8)) << 16 |
                clamped(luma + (454 * cb >> 8)) << 8 | 0xffu;
        }
    }
    FocusStacking_previewed(l->preview);
}

/* Waits for the card job on the task that started it; 1 when it read. */
static int job_done(const struct layout *l, FM_TaskId *on)
{
    reading = on;
    while (l->job->state == FM_CARDIO_BUSY)
        (void)FM_Tasks_park(*on, 0);
    reading = 0;
    return l->job->state == FM_CARDIO_DONE;
}

/* A refused job is asked for again: X-Processor Pro takes none until stock has left the SD card alone for 2 s, as after
 * it opened the shown photo. 0 when it is still refused after CARD_MS or the stack was canceled. */
static int asked_again(FM_TaskId on, unsigned int *waited)
{
    if (canceled || *waited >= CARD_MS)
        return 0;
    (void)FM_Tasks_park(on, CARD_STEP_MS);
    *waited += CARD_STEP_MS;
    return 1;
}

/* Bytes of the file, 0 when it cannot be read whole. */
static int read_file(const struct layout *l, const struct FM_PlaybackEditFile *file)
{
    unsigned int waited = 0;
    while (FM_Cardio_read(l->job, file->folder, file->name, (char *)l->file, (int)FILE_BYTES))
        if (!asked_again(fetch_task, &waited))
            return 0;
    return job_done(l, &fetch_task) && l->job->length < (int)FILE_BYTES - 1 ? l->job->length : 0;
}

static unsigned int little(const unsigned char *at, unsigned int bytes)
{
    unsigned int value = 0;
    while (bytes--)
        value = value << 8 | at[bytes];
    return value;
}

/* "2026:12:02 17:18:51" */
static struct FM_PictureEffectsTime time_of(const unsigned char *text)
{
    static const unsigned char places[] = {0, 2, 5, 8, 11, 14};
    unsigned int parts[sizeof places], i;
    for (i = 0; i < sizeof places; ++i)
        parts[i] = (text[places[i]] - '0') * 10u + (text[places[i] + 1u] - '0');
    return (struct FM_PictureEffectsTime){(unsigned short)(parts[0] * 100u + parts[1]), (unsigned char)parts[2],
                                          (unsigned char)parts[3], (unsigned char)parts[4], (unsigned char)parts[5]};
}

/* What a shot's file says of its effects. 0 when some are drawn into the photo: it cannot be stacked. */
static int read_effects(const unsigned char *file, unsigned int bytes, struct effects *effects)
{
    unsigned int size, saved_size;
    const unsigned char *value = FM_JpegTags_find(file, bytes, FM_JPEG_TAGS_MAKERNOTE, FM_PICTURE_EFFECTS_TAG, &size);
    const unsigned char *taken, *saved;
    effects->settings = value && size == 4u ? little(value, 4) : 0;
    if (!(effects->settings & FM_PICTURE_EFFECTS_DRAWN))
        return 1;
    taken = FM_JpegTags_find(file, bytes, FM_JPEG_TAGS_EXIF, DATE_TIME_ORIGINAL, &size);
    saved = FM_JpegTags_find(file, bytes, FM_JPEG_TAGS_IMAGE, DATE_TIME, &saved_size);
    if (!taken || !saved || size != DATE_BYTES || saved_size != DATE_BYTES)
        return 0;
    effects->taken = time_of(taken);
    /* A stack has its farthest shot's MakerNote and the effects drawn in; it is saved later than it was taken. */
    return (effects->settings & FM_PICTURE_EFFECTS_SERIES) && !memcmp(taken, saved, DATE_BYTES);
}

/* Whether the photo `step` numbers after the shown one is a shot of a series, by its MakerNote. A stack or an edited
 * copy keeps the mark but was saved later than it was taken. */
static int marked(const struct layout *l, int step)
{
    struct FM_PlaybackEditFile file;
    unsigned int size, taken_size, saved_size, bytes, waited = 0;
    const unsigned char *value, *taken, *saved;
    if (!name_at(&shown, step, &file))
        return 0;
    while (FM_Cardio_readAt(l->job, file.folder, file.name, (char *)l->file, (int)HEADER_BYTES, 0))
        if (!asked_again(task, &waited))
            return 0;
    if (!job_done(l, &task))
        return 0;
    bytes = (unsigned int)l->job->length;
    value = FM_JpegTags_find(l->file, bytes, FM_JPEG_TAGS_MAKERNOTE, FM_PICTURE_EFFECTS_TAG, &size);
    taken = FM_JpegTags_find(l->file, bytes, FM_JPEG_TAGS_EXIF, DATE_TIME_ORIGINAL, &taken_size);
    saved = FM_JpegTags_find(l->file, bytes, FM_JPEG_TAGS_IMAGE, DATE_TIME, &saved_size);
    return value && size == 4u && (little(value, 4) & FM_PICTURE_EFFECTS_SERIES) && taken && saved && taken_size == DATE_BYTES &&
           saved_size == DATE_BYTES && !memcmp(taken, saved, DATE_BYTES);
}

/* The unbroken run of series shots around the shown photo, at most most_shots: names the farthest, the last one, and
 * returns how many come before it; 0 when the shown photo is in no series. An automatic run shows the series' last shot,
 * so it stacks that series only, not one taken before it. */
static unsigned int find_series(const struct layout *l)
{
    unsigned int after = 0, before = 0;
    if (!marked(l, 0))
        return 0;
    while (after + 1u < most_shots && marked(l, (int)after + 1))
        ++after;
    while (after + before + 1u < most_shots && marked(l, -(int)before - 1))
        ++before;
    farthest_decoded = !after;
    (void)name_at(&shown, (int)after, &farthest);
    return after + before;
}

static unsigned char *samples_of(const struct layout *l, unsigned int slot)
{
    return l->samples + slot * l->sample_bytes;
}

/* Read and decode a shot, and sample it for the scale fit. The farthest one, number 0, is decoded already. */
static unsigned int fetch_shot(const struct layout *l)
{
    const struct FM_PlaybackEditPicture shot = {l->shot, stacked.width, stacked.height, stacked.stride};
    unsigned char *samples = FM_Caches_claim(samples_of(l, fetch.slot), l->sample_bytes, FM_CACHES_NONE);
    const unsigned char *pixels;
    struct FM_PlaybackEditFile file;
    int bytes = name_before(fetch.number, &file) ? read_file(l, &file) : 0;
    focus_stacking_status.storage = l->job->status;
    if (!bytes)
        return READ_FAILED;
    if (!read_effects(l->file, (unsigned int)bytes, &fetch.effects))
        return EFFECTS_DRAWN;
    if (!fetch.number)
        return farthest_decoded || FM_PlaybackEdit_decode(l->file, (unsigned int)bytes, &stacked) ? STACKED : DECODE_FAILED;
    if (!FM_PlaybackEdit_decode(l->file, (unsigned int)bytes, &shot))
        return DECODE_FAILED;
    pixels = FM_Caches_claim(l->shot, l->plane_bytes, FM_CACHES_NONE);
    return FM_FocusAlign_sample(samples, sampled_width(), sampled_height(), sampled(pixels), stacked.stride * 2u,
                                (fetch.ahead ? FM_CoreRows_ahead : FM_CoreRows_on)(samples, l->sample_bytes, pixels, l->plane_bytes)) ?
           STACKED : CORE1_STALLED;
}

FM_STACK_TASK(fetch_work, FETCH_STACK_BYTES);
static void fetch_work(void *argument)
{
    (void)argument;
    for (;;) {
        (void)FM_Tasks_park(fetch_task, 0);
        if (fetch.busy) {
            fetch.result = fetch_shot(fetch.layout);
            fetch.busy = 0;
            (void)FM_Tasks_wake(task);
        }
    }
}

static void start_fetch(const struct layout *l, unsigned int number, unsigned int slot, unsigned int ahead)
{
    fetch.layout = l;
    fetch.number = number;
    fetch.slot = slot;
    fetch.ahead = ahead;
    fetch.busy = 1;
    (void)FM_Tasks_wake(fetch_task);
}

static unsigned int finish_fetch(void)
{
    while (fetch.busy)
        (void)FM_Tasks_park(task, 0);
    return !FM_CoreRows_finish() ? CORE1_STALLED : fetch.result;
}

/* The engine mixes a row's last 3 pixels with the weight 32 pixels to their left (fm_image_combination.h), which can
 * take in the border the scaler left alone. With the stack's last 4 pixels in the shot, any weight keeps them. */
static void keep_last_pixels(unsigned char *shot)
{
    unsigned int pitch = stacked.stride * 2u, last = stacked.width * 2u - 8u, y;
    for (y = 0; y < stacked.height; ++y)
        memcpy(shot + y * pitch + last, stacked.pixels + y * pitch + last, 8u);
}

static int blend(const struct layout *l, unsigned char *shot, const unsigned char *mask)
{
    unsigned int pitch = stacked.stride * 2u, half = stacked.height / BLEND_BANDS & ~15u, band;
    keep_last_pixels(shot);
    for (band = 0; band < BLEND_BANDS; ++band) {
        const unsigned int first = band * half, rows = band + 1u < BLEND_BANDS ? half : stacked.height - first;
        const struct FM_ImageCombinationBlend job = {stacked.pixels + first * pitch, shot + first * pitch, pitch,
            stacked.width * 2u, rows, mask + first / FM_FOCUS_MERGE_MASK * l->mask_pitch, l->mask_pitch};
        if (FM_ImageCombination_startBlend(&job) || FM_ImageCombination_wait(BLEND_MS))
            return 0;
    }
    return 1;
}

/* Everything the processors write while stacking, through its cached addresses. */
struct cached {
    unsigned char *mask, *workspace, *samples;
    struct FM_FocusMerge *merge;
};

struct series {
    struct FM_FocusAlignMap map; /* from the farthest shot to the last one */
    struct FM_FocusAlign step;   /* from the shot before to the last one */
    unsigned int inset;          /* pixels at the last aligned shot's border that came from the stack */
};

/* Map the fetched shot onto the farthest one's places: by the resize engine when it only has to be enlarged, else also
 * shifted and turned by two shears on both cores, between the two planes. */
static unsigned int align_shot(struct layout *l, const struct cached *c, struct series *series, unsigned char **aligned,
                               unsigned int *since)
{
    const unsigned char *previous = c->samples + (fetch.slot ^ 1u) * l->sample_bytes;
    unsigned char *own = c->samples + fetch.slot * l->sample_bytes;
    struct FM_FocusAlign fit;
    struct FM_ImageScaleJob job = {l->shot, l->scaled, stacked.stride * 2u, stacked.width, stacked.height, FM_IMAGE_SCALE_ONE};
    unsigned int work_bytes, part_since;
    void *work = FM_FocusAlign_work(own, &work_bytes);
    int fitted = FM_FocusAlign_fit(previous, own, &series->step, &fit, FM_CoreRows_on(work, work_bytes, 0, 0));

    if (fitted < 0)
        return CORE1_STALLED;
    if (!fitted)
        return MOVED;
    spent(FIT, since);
    if (canceled)
        return CANCELED;
    shot_part = 1u;
    FocusStacking_progressed();
    focus_stacking_status.shift_x = fit.shift_x;
    focus_stacking_status.shift_y = fit.shift_y;
    focus_stacking_status.turn = fit.turn;
    series->step = fit;
    series->map = FM_FocusAlign_follow(&series->map, &fit);
    focus_stacking_status.moved = FM_FocusAlign_moved(&series->map, stacked.width, stacked.height);
    job.scale = (unsigned int)((series->map.xx + series->map.yy) * 0.5f * (float)FM_IMAGE_SCALE_ONE + 0.5f);
    focus_stacking_status.scale = job.scale;
    *aligned = l->scaled;
    if (focus_stacking_status.moved >= WARP_PIXELS) {
        unsigned int border = FM_FocusAlign_border(&series->map, stacked.width, stacked.height);
        unsigned int left = FM_ImageScale_inset(stacked.width > stacked.height ? stacked.width : stacked.height, job.scale);
        unsigned char *scaled = l->scaled, *spare = l->shot, *source, *output;
        struct FM_FocusAlignShears shears = FM_FocusAlign_shears(&series->map, (float)job.scale / (float)FM_IMAGE_SCALE_ONE,
                                                                 stacked.width, stacked.height);
        if (left) /* the shears take pixels up to the move further in than the engine wrote */
            left = (left + (unsigned int)focus_stacking_status.moved + 2u + 15u) & ~15u;
        border = left > border ? left : border;
        if (border > MOST_BORDER)
            return MOVED;
        part_since = now();
        if (job.scale == FM_IMAGE_SCALE_ONE)
            scaled = l->shot, spare = l->scaled;
        else if (!FM_ImageScale_run(&job, SCALE_MS))
            return SCALE_FAILED;
        scale_spent(SCALE_ENGINE, &part_since);
        {
            /* both shears at once into the spare plane, through the ring beside it, which the next shot is then decoded
             * over instead; else the row shear into the spare plane and the column shear back */
            unsigned char *ring = spare < scaled ? spare - FM_FOCUS_ALIGN_RING_BYTES : spare + l->plane_bytes;
            unsigned char *span = spare < scaled ? ring : spare, *shared;
            unsigned int span_bytes = l->plane_bytes + FM_FOCUS_ALIGN_RING_BYTES;
            int both;
            source = FM_Caches_claim(scaled, l->plane_bytes, FM_CACHES_NONE);
            shared = FM_Caches_claim(span, span_bytes, FM_CACHES_NONE);
            output = shared + (spare - span);
            scale_spent(SCALE_CLAIM, &part_since);
            both = FM_FocusAlign_shear(&shears, source, output, shared + (ring - span), stacked.width, stacked.height, job.pitch,
                                       FM_CoreRows_on(shared, span_bytes, source, l->plane_bytes));
            if (!both)
                return CORE1_STALLED;
            if (both > 0) {
                scale_spent(SCALE_ROWS, &part_since);
                FM_Caches_transfer(shared, span_bytes, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
                FM_Caches_transfer(source, l->plane_bytes, FM_CACHES_INVALIDATE, FM_CACHES_NONE);
                scale_spent(SCALE_RELEASE, &part_since);
                if (spare == l->shot)
                    l->shot = scaled, l->scaled = spare;
                scaled = spare;
            } else {
                if (!FM_FocusAlign_shiftRows(&shears.rows, source, output, stacked.width, stacked.height, job.pitch,
                                             FM_CoreRows_on(output, l->plane_bytes, source, l->plane_bytes)))
                    return CORE1_STALLED;
                scale_spent(SCALE_ROWS, &part_since);
                if (!FM_FocusAlign_shiftColumns(&shears.columns, output, source, stacked.width, stacked.height, job.pitch,
                                                FM_CoreRows_on(source, l->plane_bytes, output, l->plane_bytes)))
                    return CORE1_STALLED;
                scale_spent(SCALE_COLUMNS, &part_since);
                FM_Caches_transfer(source, l->plane_bytes, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
                FM_Caches_transfer(output, l->plane_bytes, FM_CACHES_INVALIDATE, FM_CACHES_NONE); /* the next shot is decoded there */
                scale_spent(SCALE_RELEASE, &part_since);
            }
        }
        *aligned = scaled;
        job.output = scaled;
        job.scale = FM_IMAGE_SCALE_ONE; /* the border below is the shears' */
        FM_ImageScale_fillBorder(&job, stacked.pixels, border + SCALED_BORDER);
        scale_spent(SCALE_BORDER, &part_since);
        series->inset = border ? border + SCALED_BORDER : 0u;
    } else {
        focus_stacking_status.moved = 0.0f;
        series->inset = job.scale > FM_IMAGE_SCALE_ONE ? FM_ImageScale_inset(stacked.width, job.scale) + SCALED_BORDER : 0u;
        if (job.scale == FM_IMAGE_SCALE_ONE)
            *aligned = l->shot;
        else if (!FM_ImageScale_run(&job, SCALE_MS))
            return SCALE_FAILED;
        else /* the stack's own pixels in the border: no seam for the merge to take for detail, and nothing stale to mix in */
            FM_ImageScale_fillBorder(&job, stacked.pixels, SCALED_BORDER);
    }
    spent(SCALE, since);
    shot_part = 2u;
    FocusStacking_progressed();
    return STACKED;
}

/* Mix in the shot being fetched, and have the next one fetched. A shot that cannot be aligned with the last one mixed in
 * is left out, and the next one is aligned with that one instead (kit 136 A1: the nearest shot had moved). If none could
 * be aligned, the last one is mixed in as it is: a stack is always saved, and the series is still there. */
static unsigned int mix_shot(struct layout *l, const struct cached *c, struct series *series, unsigned int *since)
{
    struct FM_FocusMergePicture picture = {0, stacked.stride * 2u};
    const struct series kept = *series;
    const unsigned int slot = fetch.slot, next = focus_stacking_status.mixed + focus_stacking_status.skipped + 2u;
    unsigned char *aligned;
    unsigned int inset, more = next <= focus_stacking_status.shots, result = finish_fetch();
    spent(WAIT, since);
    if (result == STACKED)
        result = align_shot(l, c, series, &aligned, since);
    if (result == STACKED && canceled)
        result = CANCELED;
    if (result == MOVED) {
        *series = kept;
        if (more || focus_stacking_status.mixed) {
            ++focus_stacking_status.skipped;
            if (more)
                start_fetch(l, next, slot, 0);
            return MOVED;
        }
        ++focus_stacking_status.unaligned;
        aligned = l->shot;
        result = STACKED;
    }
    if (result != STACKED)
        return result;
    inset = series->inset;
    picture.pixels = FM_Caches_claim((void *)aligned, l->plane_bytes, FM_CACHES_NONE);
    if (!FM_FocusMerge_look(c->merge, &picture,
                            FM_CoreRows_on(c->workspace, l->workspace_bytes, picture.pixels, l->plane_bytes)))
        return CORE1_STALLED;
    if (more && aligned == l->scaled) /* else the next one would be decoded over this one */
        start_fetch(l, next, slot ^ 1u, 1);
    FM_FocusMerge_add(c->merge, inset, c->mask, l->mask_pitch);
    FM_Caches_transfer(c->mask, l->mask_bytes, FM_CACHES_CLEAN, FM_CACHES_NONE);
    spent(MAPS, since);
    result = blend(l, aligned, l->mask) ? STACKED : BLEND_FAILED;
    spent(MIX, since);
    if (more && aligned != l->scaled)
        start_fetch(l, next, slot ^ 1u, 0);
    return result;
}

static unsigned int stack_shots(void)
{
    struct effects effects;
    struct layout l;
    struct cached c;
    struct FM_FocusMergePicture picture = {0, stacked.stride * 2u};
    struct series series = {FM_FOCUS_ALIGN_SAME, {0}, 0u};
    unsigned int result = STACKED, start = now(), since = start;

    shot_part = 0u;
    if (canceled)
        return CANCELED;
    if (!lay_out(&l))
        return NO_MEMORY;
    memset(l.job, 0, sizeof(*l.job));
    focus_stacking_status.shots = find_series(&l);
    if (!focus_stacking_status.shots)
        return canceled ? CANCELED : NO_SERIES;
    FocusStacking_progressed();
    start_fetch(&l, 0, 1u, 0);
    result = finish_fetch();
    if (result != STACKED)
        return result;
    effects = fetch.effects;
    spent(WAIT, &since);
    c.workspace = FM_Caches_claim(l.workspace, l.workspace_bytes, FM_CACHES_NONE);
    c.mask = FM_Caches_claim(l.mask, l.mask_bytes, FM_CACHES_NONE);
    c.samples = FM_Caches_claim(l.samples, 2u * l.sample_bytes, FM_CACHES_NONE);
    picture.pixels = FM_Caches_claim(stacked.pixels, l.plane_bytes, FM_CACHES_NONE);
    if (!FM_FocusAlign_sample(c.samples, sampled_width(), sampled_height(), sampled(picture.pixels), picture.pitch,
                              FM_CoreRows_on(c.samples, l.sample_bytes, picture.pixels, l.plane_bytes)) ||
        !(c.merge = FM_FocusMerge_first(c.workspace, stacked.width, stacked.height, &picture,
                                        FM_CoreRows_on(c.workspace, l.workspace_bytes, picture.pixels, l.plane_bytes))))
        result = CORE1_STALLED;
    spent(MAPS, &since);
    if (result == STACKED)
        draw_preview(&l);
    if (result == STACKED && focus_stacking_status.shots)
        start_fetch(&l, 1u, 1u, 0);
    while (result == STACKED && focus_stacking_status.mixed + focus_stacking_status.skipped < focus_stacking_status.shots) {
        result = canceled ? CANCELED : mix_shot(&l, &c, &series, &since);
        focus_stacking_status.mixed += result == STACKED;
        publish();
        shot_part = 0u;
        if (result == STACKED)
            draw_preview(&l);
        if (result == MOVED)
            result = STACKED;
        FocusStacking_progressed();
    }
    (void)finish_fetch(); /* after a failure the next shot is still being fetched */
    if (result == STACKED && canceled) /* DISP/BACK while the last shot was mixed in */
        result = CANCELED;
    FM_Caches_transfer(c.workspace, l.workspace_bytes, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    FM_Caches_transfer(c.samples, 2u * l.sample_bytes, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    spent(WAIT, &since);
    if (result == STACKED && !FM_PictureEffects_finish(stacked.pixels, stacked.width, stacked.height, stacked.stride * 2u,
                                                       effects.settings, &effects.taken))
        result = EFFECTS_FAILED;
    spent(EFFECTS, &since);
    spent(ALL, &start);
    return result;
}

/* The build checks this entry's and fetch_work's deepest call paths against their stacks (lib/stack-budget).
 * FM_FocusMerge_bytes once held 3 KiB of this one, which left the task 120 bytes of its 4 KiB. */
FM_STACK_TASK(work, STACK_BYTES);
static void work(void *argument)
{
    int held;
    (void)argument;
    for (;;) {
        (void)FM_Tasks_park(task, 0);
        if (working) {
            focus_stacking_status = (struct focus_stacking_status){.result = RUNNING};
            memset(FocusStacking_scaleCounts, 0, sizeof FocusStacking_scaleCounts);
            publish();
            FocusStacking_progressed();
            (void)FM_CoreRows_takeCounts();
            held = !FM_PowerHold_take();
            const unsigned int result = stack_shots();
            if (held)
                FM_PowerHold_give();
            focus_stacking_status.rows = FM_CoreRows_takeCounts();
            publish();
            focus_stacking_status.result = result;
            publish();
            working = 0;
            FocusStacking_progressed();
            FocusStacking_ended(focus_stacking_status.result == STACKED  ? FocusStacking_End_SAVED :
                                focus_stacking_status.result == CANCELED ? FocusStacking_End_CANCELED :
                                                                           FocusStacking_End_FAILED);
            FM_PlaybackEdit_finish(focus_stacking_status.result == STACKED     ? FM_PLAYBACK_EDIT_SAVE :
                                   focus_stacking_status.result == NO_SERIES && !automatic_run ? FM_PLAYBACK_EDIT_STOCK :
                                                                               FM_PLAYBACK_EDIT_DISCARD);
        }
    }
}

int FocusStacking_progress(struct FocusStacking_Progress *progress)
{
    enum FocusStacking_Hold holding = FocusStacking_holding();
    unsigned int shots = working || holding == FocusStacking_Hold_STACKING ? focus_stacking_status.shots : 0u;
    progress->done = focus_stacking_status.mixed + focus_stacking_status.skipped + 1u;
    progress->total = shots ? shots + 1u : 0u;
    progress->part = shot_part;
    progress->skipped = focus_stacking_status.skipped;
    progress->message = holding == FocusStacking_Hold_NOTICE           ? FocusStacking_Message_NOT_SAVED :
                        working || !FocusStacking_stackShown()         ? FocusStacking_Message_NONE :
                        focus_stacking_status.unaligned                ? FocusStacking_Message_MOVED :
                        focus_stacking_status.skipped                  ? FocusStacking_Message_SKIPPED :
                                                                         FocusStacking_Message_NONE;
    return working ? 2 : holding != FocusStacking_Hold_NONE || progress->message != FocusStacking_Message_NONE;
}

/* RESIZE has decoded the shown photo. The automatic flow never leaves RESIZE to stock: what it cannot stack ends with
 * no file. */
static int start(const struct FM_PlaybackEditPicture *decoded, const struct FM_PlaybackEditMemory *lent)
{
    static const struct FM_TaskConfig config = {
        .channel = 0, .priority = 12, .stack_bytes = STACK_BYTES, .entry = work,
        .context = 0, .stack = stack, .name = "focus stacking", .cores = 1
    };
    static const struct FM_TaskConfig fetch_config = {
        .channel = 0, .priority = 11, .stack_bytes = FETCH_STACK_BYTES, .entry = fetch_work,
        .context = 0, .stack = fetch_stack, .name = "focus shots", .cores = 1
    };
    unsigned int series_shots = 0;
    enum FocusStacking_Auto automatic = FocusStacking_takeAuto(&series_shots);
    canceled = automatic == FocusStacking_Auto_CANCELED;
    if (automatic == FocusStacking_Auto_REFUSED || working ||
        (task == 0 && !FM_Tasks_start(&config, &task)) || (fetch_task == 0 && !FM_Tasks_start(&fetch_config, &fetch_task)) ||
        !FM_PlaybackEdit_photo(&shown)) {
        if (automatic == FocusStacking_Auto_NONE)
            return 0;
        if (!FM_PlaybackEdit_discardSays())
            FocusStacking_ended(FocusStacking_End_FAILED);
        FM_PlaybackEdit_finish(FM_PLAYBACK_EDIT_DISCARD);
        return 1;
    }
    stacked = *decoded;
    memory = *lent;
    automatic_run = automatic != FocusStacking_Auto_NONE;
    most_shots = automatic_run && series_shots && series_shots < MOST_SHOTS ? series_shots : MOST_SHOTS;
    working = 1;
    if (FM_Tasks_wake(task))
        return 1;
    working = 0;
    if (!automatic_run)
        return 0;
    FM_PlaybackEdit_finish(FM_PLAYBACK_EDIT_DISCARD);
    return 1;
}

/* While a stack is made, and from the end of a series to stack until its stack is shown or the camera is back in
 * shooting, keys do nothing, as while stock processes: DISP/BACK alone cancels a stack not yet saved. A shot is
 * fitted, aligned and mapped in tens of seconds each on the camera (kit 132 A1), so the stack checks for it between
 * those steps as well as between shots. The PLAY that opens the last shot is the flow's own. */
#define KEY_POWER 6u
#define KEY_DISP_BACK 9u
static unsigned int notice_key = ~0u; /* the key that closed the notice: its repeats and release go with it */
static int keys(unsigned int code, unsigned int operation, unsigned int phase)
{
    const enum FocusStacking_Hold holding = FocusStacking_holding();
    (void)operation;
    if (code == notice_key && phase != X70_MENU_KEY_PRESS) {
        if (phase == X70_MENU_KEY_RELEASE) notice_key = ~0u;
        return 1;
    }
    if (holding == FocusStacking_Hold_NOTICE && code != KEY_POWER && code < X70_MENU_KEY_NOTIFICATION_MIN) {
        if (phase == X70_MENU_KEY_PRESS) {
            notice_key = code;
            FocusStacking_noticeSeen();
        }
        return 1;
    }
    if (!(working || holding) || code == KEY_POWER || code >= X70_MENU_KEY_NOTIFICATION_MIN ||
        (holding == FocusStacking_Hold_OPENING && code == FM_PlaybackEdit_playKey()))
        return 0;
    if (phase == X70_MENU_KEY_PRESS && code == KEY_DISP_BACK) {
        canceled |= working;
        FocusStacking_back();
    }
    return 1;
}

static void focus_stack_start(void)
{
    (void)FM_PlaybackEditOnResize(start);
    (void)FM_Input_keyFilterRegister(keys);
}
FM_ON(FM_BootScreenOn, focus_stack_start);
