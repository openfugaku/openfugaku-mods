/* The look on the small pictures of a shot whose main JPEG is processed at its own begin
 * (continuous drive, brackets, a crop). Part of resize.c.
 *
 * The resize task only records where stock put the picture inside the 320 x 240 canvas: in a burst
 * it runs while the passes still own the preceding main JPEG, and waiting there would hold up the
 * next development. The encode task names the shot whose thumbnail it encodes and waits. The JPEG
 * task then runs the passes on the preview's picture area and averages the 160 x 120 thumbnail
 * from the result, as stock had derived it from the plain preview. The passes' fixed costs are
 * large for so small a picture: on the encode task (priority 6) they delayed the next exposure
 * until a held CL burst ended after one frame, while the JPEG task (priority 9) gives way to it. */
#include "fm_caches.h"
#include "../include/fm_still_queries.h"

enum { CANVAS_WIDTH = 320, CANVAS_HEIGHT = 240, CANVAS_PITCH = 640, THUMB_PITCH = 320, REMEMBERED = 4, LINE_MASK = 63 };

/* state: 0 empty, odd while the resize task writes, else a value no earlier entry had. */
struct small_preview {
    const unsigned char *shot;
    unsigned int frame, source, width, height, state;
};
static struct small_preview remembered[REMEMBERED];
static unsigned int remember_next, remember_state;
volatile unsigned int FM_XppStill_smallRefused;
/* The shot whose thumbnail encode is in progress; written by the encode task. */
static const unsigned char *small_shot;

/* Resize task. A frame's thumbnail encode follows its resize through a stock dependency. */
static void remember_preview(const unsigned char *shot, const struct plane_descriptor *out)
{
    /* A shot record has one live preview: replace what an earlier frame left unused. */
    struct small_preview *entry = 0;
    for (unsigned int i = 0; i < REMEMBERED && !entry; ++i)
        if (__atomic_load_n(&remembered[i].state, __ATOMIC_ACQUIRE) && remembered[i].shot == shot)
            entry = &remembered[i];
    for (unsigned int i = 0; i < REMEMBERED && !entry; ++i)
        if (!__atomic_load_n(&remembered[i].state, __ATOMIC_ACQUIRE))
            entry = &remembered[i];
    if (!entry)
        entry = &remembered[remember_next++ % REMEMBERED];
    remember_state = remember_state + 2u ? remember_state + 2u : 2u;
    __atomic_store_n(&entry->state, remember_state | 1u, __ATOMIC_SEQ_CST);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    entry->shot = shot;
    entry->frame = *(const volatile unsigned short *)(shot + SHOT_FRAME);
    entry->source = out->source;
    entry->width = out->width_bytes / 2;
    entry->height = out->height;
    __atomic_store_n(&entry->state, remember_state, __ATOMIC_RELEASE);
}

static int preview_of(const unsigned char *shot, unsigned int frame, struct small_preview *out)
{
    for (unsigned int i = 0; i < REMEMBERED; ++i) {
        unsigned int state = __atomic_load_n(&remembered[i].state, __ATOMIC_ACQUIRE);
        if (!state || (state & 1u))
            continue;
        *out = remembered[i];
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        /* The copy counts only if the resize task has not reused the entry meanwhile. */
        if (out->shot == shot && out->frame == frame &&
            __atomic_compare_exchange_n(&remembered[i].state, &state, 0u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            return 1;
    }
    return 0;
}

/* Two rows of four pixels (two packed pairs) make one thumbnail pair. */
static void average_thumbnail(const unsigned char *preview, unsigned char *thumbnail,
                              unsigned int first, unsigned int end)
{
    const unsigned int order = xpp_still_plane_order;
    const unsigned int y0 = order & 3u, y1 = order >> 8 & 3u, cb = order >> 16 & 3u, cr = order >> 24 & 3u;
    for (unsigned int row = first; row < end; ++row) {
        const unsigned char *a = preview + 2u * row * CANVAS_PITCH, *b = a + CANVAS_PITCH;
        unsigned char *out = thumbnail + row * THUMB_PITCH;
        for (unsigned int x = 0; x < THUMB_PITCH; x += 4, a += 8, b += 8) {
            out[x + y0] = (a[y0] + a[y1] + b[y0] + b[y1] + 2u) >> 2;
            out[x + y1] = (a[4 + y0] + a[4 + y1] + b[4 + y0] + b[4 + y1] + 2u) >> 2;
            out[x + cb] = (a[cb] + a[4 + cb] + b[cb] + b[4 + cb] + 2u) >> 2;
            out[x + cr] = (a[cr] + a[4 + cr] + b[cr] + b[4 + cr] + 2u) >> 2;
        }
    }
}

/* The picture area that the main JPEG keeps, as a rectangle of the preview. */
static int small_area(const unsigned char *shot, const struct small_preview *entry, unsigned int canvas,
                      unsigned int channel[6])
{
    const struct plane_descriptor *primary = (const void *)(shot + SHOT_PRIMARY);
    unsigned int width = primary->width_bytes / 2, height = primary->height;
    unsigned int left = 0, top = 0, right = entry->width, bottom = entry->height;
    unsigned int x = (entry->source - canvas) % CANVAS_PITCH, y = (entry->source - canvas) / CANVAS_PITCH;
    FM_StillRect crop;
    if (entry->source < canvas || (x & 3u) || x + entry->width * 2u > CANVAS_PITCH || y >= CANVAS_HEIGHT ||
        entry->height > CANVAS_HEIGHT - y || !width || !height)
        return 0;
    if (FM_XppStillSavedWindow(0, 0, width, height, &crop)) {
        left = (crop.x * entry->width / width + 1u) & ~1u;
        top = crop.y * entry->height / height;
        right = ((crop.x + crop.width) * entry->width / width) & ~1u;
        bottom = (crop.y + crop.height) * entry->height / height;
    }
    if (right > entry->width || bottom > entry->height || right < left + 16u || bottom < top + 16u)
        return 0;
    channel[0] = CANVAS_WIDTH;
    channel[1] = x / 2u + left;
    channel[2] = y + top;
    channel[3] = right - left;
    channel[4] = bottom - top;
    channel[5] = canvas;
    return 1;
}

static int owned_upstream(const unsigned char *shot, unsigned int frame)
{
    for (unsigned int i = 0; i < XPP_STILL_RESIZE_TICKETS; ++i)
        if ((ticket_state(&owner[i]) & PHASE_MASK) == READY && same_shot(&owner[i], shot, frame))
            return 1;
    return 0;
}

/* One thumbnail at a time, on the JPEG task. */
static struct {
    unsigned int channel[6];
    unsigned int preview, thumbnail, first, end;
} small;

const unsigned int *FM_XppStill_smallPrepare(const unsigned char *request, const unsigned char **out)
{
    const unsigned int *channel = (const void *)(request + 0xa0);
    const unsigned char *shot = __atomic_load_n(&small_shot, __ATOMIC_ACQUIRE);
    if (!shot || channel[3] != CANVAS_WIDTH / 2)
        return 0;
    const struct plane_descriptor *thumbnail = (const void *)(shot + SHOT_THUMBNAIL);
    const struct plane_descriptor *preview = (const void *)(shot + SHOT_PREVIEW);
    unsigned int frame = *(const volatile unsigned short *)(shot + SHOT_FRAME);
    struct small_preview entry;
    if (channel[5] != thumbnail->source || !preview_of(shot, frame, &entry) || input_ccd_raw[0] == RAW_ONLY ||
        !normal_capture(shot) || owned_upstream(shot, frame))
        return 0;
    if (preview->format || preview->pitch_bytes != CANVAS_PITCH || preview->width_bytes != CANVAS_PITCH ||
        preview->height != CANVAS_HEIGHT || (preview->source & LINE_MASK) ||
        thumbnail->format || thumbnail->pitch_bytes != THUMB_PITCH || thumbnail->width_bytes != THUMB_PITCH ||
        thumbnail->height != CANVAS_HEIGHT / 2 || (thumbnail->source & LINE_MASK) ||
        !small_area(shot, &entry, preview->source, small.channel) ||
        xpp_still_mapped_rw(preview->source, CANVAS_HEIGHT * CANVAS_PITCH) ||
        xpp_still_mapped_rw(thumbnail->source, CANVAS_HEIGHT / 2 * THUMB_PITCH)) {
        ++FM_XppStill_smallRefused;
        return 0;
    }
    small.preview = preview->source;
    small.thumbnail = thumbnail->source;
    small.first = (entry.source - preview->source) / CANVAS_PITCH / 2u;
    small.end = ((entry.source - preview->source) / CANVAS_PITCH + entry.height + 1u) / 2u;
    *out = shot;
    return small.channel;
}

void FM_XppStill_smallFinish(void)
{
    unsigned char *thumbnail = (unsigned char *)small.thumbnail, *rows = thumbnail + small.first * THUMB_PITCH;
    unsigned int bytes = (small.end - small.first) * THUMB_PITCH;
    /* The passes cleaned the rows they wrote; stock's bars may be in either state. */
    FM_Caches_transfer((void *)small.preview, CANVAS_HEIGHT * CANVAS_PITCH, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    FM_Caches_transfer(rows, bytes, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    average_thumbnail((const unsigned char *)small.preview, thumbnail, small.first, small.end);
    FM_Caches_transfer(rows, bytes, FM_CACHES_CLEAN, FM_CACHES_NONE);
}
