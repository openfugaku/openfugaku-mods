#if defined(__arm__) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif
/* Cold-text RAW conversion draft/full pass runner & straighten rotation
 * (lives in data_text_sources / located-1 on X-T20). */
#include "../include/xpp_still_arena.h"
#include "../include/xpp_still_conversion.h"
#include "../include/xpp_conversion_cache.h"
#ifdef XPP_STILL_RAW_EDITOR
#include "passes.h"
#include "fm_xpp_conversion_lease.h"
#include "fm_plane_rotate.h"
#include <stdint.h>

struct raw_plane_descriptor {
    unsigned int format, source, bytes, pitch_bytes, width_bytes, height, flags;
};

/* Stock's blocking plane resize: r0 shot, r1 source and r2 destination 11-word
 * requests, r3 an optional intermediate request, then (0, 2, 0, 0) on the
 * stack as at its RAW CONVERSION call sites. Returns 0 when it refused. */
extern unsigned int record_resize_plane_wait(const unsigned char *shot, const unsigned int *source,
                                             unsigned int *out, unsigned int *work,
                                             unsigned int a4, unsigned int a5, unsigned int a6, unsigned int a7)
    __attribute__((long_call));

extern int FM_Xt20Raw_straighten(void);
extern int FM_Xt20Raw_mirror(void);
extern int FM_Xt20Raw_mirrorVertical(void);
extern int dispatch_delay_request(unsigned int milliseconds) __attribute__((long_call));
extern unsigned int dispatch_elapsed_milliseconds(unsigned int since) __attribute__((long_call));

/* The light pass's optional full-plane source (../light.c): before stock resizes, hand
 * it the developed plane and the draft size; the draft pass reads the full plane once itself. */
extern void FM_Xt20DraftSource(const unsigned char *plane, unsigned int width, unsigned int height,
    unsigned int stride, unsigned int draft_width, unsigned int draft_height);

enum {
    PRIMARY = 0x70,
    WIDTH = 6000, HEIGHT = 4000,
    /* The editor shows 720x480 of it; within 8:1 of the 6000-pixel picture. */
    DRAFT_WIDTH = 768, DRAFT_HEIGHT = 512,
    DRAFT_ARENA = 0x120000,       /* the widest effect arena (MIST, 0x111fc0) with room */
    CROP_SOURCE_FLAG = 0x400000,
};

static unsigned int rotate_last_yield_ms;

static void rotate_yield(void *context)
{
    (void)context;
    const unsigned int now = dispatch_elapsed_milliseconds(0);
    if (now - rotate_last_yield_ms >= 100u) {
        rotate_last_yield_ms = now;
        (void)dispatch_delay_request(0u);
    }
}

/* Turns skipped because no scratch was free: that JPEG was saved unstraightened. */
volatile unsigned int FM_XppStill_rotateFailed;

static void rotate_plane(unsigned int base, unsigned int width, unsigned int height, int angle)
{
    const unsigned int bytes = FM_PlaneRotate_scratchBytes(width, width * 2u, height);
    unsigned char *scratch = FM_XppStillArena_reserve(bytes, 1u);
    if (!scratch) {
        ++FM_XppStill_rotateFailed;
        return;
    }
    rotate_last_yield_ms = dispatch_elapsed_milliseconds(0);
    FM_PlaneRotate_rotate422((unsigned char *)base, width, height, width * 2u, angle, scratch, bytes,
                             rotate_yield, 0);
    FM_XppStillArena_release(scratch, 1u);
}

static void mirror_plane(unsigned int base, unsigned int width, unsigned int height, int vertical)
{
    rotate_last_yield_ms = dispatch_elapsed_milliseconds(0);
    (void)FM_PlaneRotate_mirror422((unsigned char *)base, width, height, width * 2u,
                                   vertical ? FM_PLANE_MIRROR_UP_DOWN : FM_PLANE_MIRROR_LEFT_RIGHT,
                                   rotate_yield, 0);
}

static void request(unsigned int words[11], const struct raw_plane_descriptor *plane)
{
    const unsigned int *from = (const unsigned int *)plane;
    for (unsigned int i = 0; i < 11; ++i)
        words[i] = i < 7 ? from[i] : 0;
}

static int convert_draft(struct raw_plane_descriptor *source, const struct raw_plane_descriptor *out,
                         unsigned int job, int angle, int mirror, int mirror_vertical)
{
    const unsigned int bytes = DRAFT_WIDTH * DRAFT_HEIGHT * 2u;
    const unsigned char *shot = (const unsigned char *)source - PRIMARY;
    unsigned int from[11], to[11], work[11], rounded = 0, first = 0, cached;
    /* Whole sections for the draft and, after it, the effect arena (MIST's is 1.1 MB), so the CPU stages
     * run cached; else the old uncached lease and an arena of its own. */
    void *scratch = FM_XppConversionCache_reserve(bytes + DRAFT_ARENA, &rounded, 0);
    if (!scratch) {
        rounded = 0;
        scratch = FM_XppGraphics_reserveConversion(bytes, 64u);
    }
    if (!scratch)
        return 0;
    /* Hand the full developed plane to the halation pass before the stock resize averages it down. */
    FM_Xt20DraftSource((const unsigned char *)(uintptr_t)source->source,
        source->width_bytes >> 1u, source->height, source->pitch_bytes, DRAFT_WIDTH, DRAFT_HEIGHT);
    request(from, source);
    from[6] |= CROP_SOURCE_FLAG;
    request(to, out);
    to[1] = (unsigned int)scratch;
    to[2] = bytes;
    to[3] = to[4] = DRAFT_WIDTH * 2u;
    to[5] = DRAFT_HEIGHT;
    for (unsigned int i = 0; i < 11; ++i) work[i] = 0;
    int done = 0;
    if (record_resize_plane_wait(shot, from, to, work, 0u, 2u, 0u, 0u)) {
        cached = rounded ? FM_XppConversionCache_on((unsigned int)scratch, rounded, &first) : 0;
        if (rounded)
            FM_XppStillArena_offer((unsigned char *)scratch + bytes, rounded - bytes);
        FM_XppStill_runConversion((unsigned int)scratch, DRAFT_WIDTH, DRAFT_HEIGHT, job);
        if (mirror)
            mirror_plane((unsigned int)scratch, DRAFT_WIDTH, DRAFT_HEIGHT, mirror_vertical);
        if (angle)
            rotate_plane((unsigned int)scratch, DRAFT_WIDTH, DRAFT_HEIGHT, angle);
        FM_XppStillArena_offer(0, 0);
        FM_XppConversionCache_off(first, cached);
        request(from, source);
        for (unsigned int i = 0; i < 11; ++i) work[i] = 0;
        done = record_resize_plane_wait(shot, to, from, work, 0u, 2u, 0u, 0u) != 0;
    }
    (void)FM_XppGraphics_releaseConversion(scratch);
    return done;
}

/* 1 when the preview ran on a draft that was scaled back into the developed plane. */
int FM_Xt20Raw_convertPasses(void *source_v, const void *out_v, unsigned int job, unsigned int preview)
{
    struct raw_plane_descriptor *source = (struct raw_plane_descriptor *)source_v;
    const struct raw_plane_descriptor *out = (const struct raw_plane_descriptor *)out_v;
    /* A preview is drawn straightened by the editor's plane; only the JPEG rotates the picture. */
    const int angle = preview ? 0 : FM_Xt20Raw_straighten();
    const int mirror = FM_Xt20Raw_mirror();
    const int mirror_vertical = FM_Xt20Raw_mirrorVertical();
    /* A preview with no pass, mirror or turn keeps stock's full-size development (the editor's zoom). */
    if (preview && !mirror && !FM_XppStill_conversionWanted(job)) return 0;
    if (preview == 1u && convert_draft(source, out, job, angle, mirror, mirror_vertical)) return 1;
    {
        const unsigned int width = source->width_bytes >> 1, height = source->height;
        /* The developed picture's inner whole sections run cached; its edge rows stay uncached. */
        unsigned int first = 0;
        const unsigned int cached = FM_XppConversionCache_on(source->source, source->pitch_bytes * height, &first);
        if (source->pitch_bytes != source->width_bytes) {
            /* Stock's image-size step keeps the developed picture at the
             * 6000-pixel row pitch with the selected width/height; pack the
             * rows for the passes and the encoder. */
            unsigned char *const base = (unsigned char *)(unsigned int)source->source;
            for (unsigned int row = 1; row < height; ++row) {
                unsigned char *const to = base + row * source->width_bytes;
                const unsigned char *const from = base + row * source->pitch_bytes;
                for (unsigned int i = 0; i < source->width_bytes; ++i) to[i] = from[i];
            }
            source->pitch_bytes = source->width_bytes;
            source->bytes = source->width_bytes * height;
        }
        FM_XppStill_runConversion(source->source, width, height, job);
        if (mirror)
            mirror_plane(source->source, width, height, mirror_vertical);
        if (angle)
            rotate_plane(source->source, width, height, angle);
        FM_XppConversionCache_off(first, cached);
    }
    return 0;
}
#endif
