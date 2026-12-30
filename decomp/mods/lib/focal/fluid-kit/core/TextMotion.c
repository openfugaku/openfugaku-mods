#include "TextMotion.h"
#include "FluidMath.h"
#include <string.h>

static int digit(char byte) { return byte >= '0' && byte <= '9'; }

/* A trailing number may carry a sign and punctuation. Count a decimal point
 * from the end so its digits retain their place across thousands separators
 * and digit carries. */
static void number_run(struct Focal_FluidTextRun *run)
{
    unsigned int end = run->count;
    while (end && !digit(run->glyphs[end - 1].bytes[0])) --end;
    unsigned int start = end;
    while (start) {
        const char byte = run->glyphs[start - 1].bytes[0];
        if (!digit(byte) && byte != '.' && byte != ',') break;
        --start;
    }
    unsigned int decimal = end;
    for (unsigned int i = start; i < end; ++i) {
        if (run->glyphs[i].bytes[0] == '.') decimal = i;
    }
    unsigned char place = 0;
    unsigned char fractional_place = FOCAL_FLUID_TEXT_GLYPHS;
    float whole = 0, fraction = 0, scale = 1;
    for (unsigned int i = start; i < end; ++i) {
        const char byte = run->glyphs[i].bytes[0];
        if (!digit(byte)) continue;
        if (i < decimal) whole = whole * 10 + (byte - '0');
        else {
            scale *= 0.1f;
            fraction += (byte - '0') * scale;
            run->glyphs[i].place = ++fractional_place;
        }
    }
    for (unsigned int i = decimal; i > start; --i) {
        struct Focal_FluidTextGlyph *glyph = &run->glyphs[i - 1];
        if (digit(glyph->bytes[0])) glyph->place = ++place;
    }
    run->number = whole + fraction;
    if (start && run->glyphs[start - 1].bytes[0] == '-') run->number = -run->number;
}

int Focal_FluidTextRun_read(struct Focal_FluidTextRun *run, const char *text, int roll_digits)
{
    run->count = 0;
    run->width = 0;
    run->number = 0;
    for (const char *at = text; at && *at;) {
        if (*at == '\n' || *at == '\r' || run->count == FOCAL_FLUID_TEXT_GLYPHS) return 0;
        const unsigned char lead = (unsigned char)*at;
        const unsigned int length = lead < 0x80 ? 1 :
            lead >= 0xc2 && lead <= 0xdf ? 2 :
            lead >= 0xe0 && lead <= 0xef ? 3 :
            lead >= 0xf0 && lead <= 0xf4 ? 4 : 0;
        if (!length) return 0;
        for (unsigned int i = 1; i < length; ++i) {
            if (((unsigned char)at[i] & 0xc0u) != 0x80u) return 0;
        }
        struct Focal_FluidTextGlyph *glyph = &run->glyphs[run->count++];
        *glyph = (struct Focal_FluidTextGlyph){.length = length};
        memcpy(glyph->bytes, at, length);
        at += length;
    }
    if (roll_digits) number_run(run);
    return 1;
}

static int same_glyph(const struct Focal_FluidTextGlyph *a, const struct Focal_FluidTextGlyph *b)
{
    return a->length == b->length && a->place == b->place &&
        memcmp(a->bytes, b->bytes, a->length) == 0;
}

static float mix(float from, float to, float t) { return from + (to - from) * t; }

void Focal_FluidTextMotion_attach(struct Focal_FluidTextMotion *motion, uint32_t layer_id)
{
    /* The glyphs are laid out from the progress, so the owner follows. */
    Focal_FluidMotion_attach(&motion->progress, layer_id, 0, 1);
}

float Focal_FluidTextMotion_progress(const struct Focal_FluidTextMotion *motion)
{
    return fluid_min(1, fluid_max(0, motion->progress.channels[0].position));
}

struct Focal_FluidTextPose Focal_FluidTextMotion_pose(const struct Focal_FluidTextMotion *motion,
    unsigned int index)
{
    const struct Focal_FluidTextTrack *track = &motion->tracks[index];
    const float t = Focal_FluidTextMotion_progress(motion);
    return (struct Focal_FluidTextPose){
        mix(track->from.x, track->glyph.x, t),
        mix(track->from.y, track->end_y, t),
        mix(track->from.alpha, index < motion->target_count ? 1 : 0, t),
    };
}

float Focal_FluidTextMotion_width(const struct Focal_FluidTextMotion *motion)
{
    return mix(motion->from_width, motion->width, Focal_FluidTextMotion_progress(motion));
}

/* The progress spring at rest on `value`. Its stiffness (260) and damping
 * (30) are the upstream Text examples': omega 16.1245, damping ratio
 * 15 / omega. */
static void settle(struct Focal_FluidTextMotion *motion, float value)
{
    static const struct Focal_FluidSpringSet springs = {
        .shared = {0.38966661f, 0.06973949f, 0.06973949f},
    };
    if (motion->progress.count) Focal_FluidMotion_rest(&motion->progress, &value, 0);
    else Focal_FluidMotion_init(&motion->progress, &value, 1, &springs, 0.005f, 0, 0);
}

static void finish(struct Focal_FluidTextMotion *motion)
{
    settle(motion, 1);
    motion->count = motion->target_count;
    motion->moving = 0;
}

void Focal_FluidTextMotion_set(struct Focal_FluidTextMotion *motion,
    const struct Focal_FluidTextRun *run, float height, int instant, double now_ms)
{
    if (instant || !motion->initialized) {
        motion->initialized = 1;
        motion->width = motion->from_width = run->width;
        motion->number = run->number;
        motion->target_count = run->count;
        for (unsigned int i = 0; i < run->count; ++i)
            motion->tracks[i] = (struct Focal_FluidTextTrack){.glyph = run->glyphs[i]};
        finish(motion);
        return;
    }
    unsigned int same = 0;
    if (run->count == motion->target_count) {
        while (same < run->count && same_glyph(&run->glyphs[same], &motion->tracks[same].glyph)) ++same;
        if (same == run->count) {
            /* Font measurements can become exact after glyphs are prepared.
             * Keep the current spring and update only the final metrics. */
            motion->width = run->width;
            for (unsigned int i = 0; i < run->count; ++i) motion->tracks[i].glyph.x = run->glyphs[i].x;
            return;
        }
    }

    struct {
        struct Focal_FluidTextGlyph glyph;
        struct Focal_FluidTextPose pose;
        unsigned char used;
    } previous[FOCAL_FLUID_TEXT_TRACKS];
    const unsigned int previous_count = motion->count;
    for (unsigned int i = 0; i < previous_count; ++i) {
        previous[i].glyph = motion->tracks[i].glyph;
        previous[i].pose = Focal_FluidTextMotion_pose(motion, i);
        previous[i].used = 0;
    }
    const float roll = run->number > motion->number ? height :
        run->number < motion->number ? -height : 0;
    motion->from_width = Focal_FluidTextMotion_width(motion);
    motion->number = run->number;
    motion->width = run->width;
    motion->target_count = motion->count = run->count;
    for (unsigned int i = 0; i < run->count; ++i) {
        const struct Focal_FluidTextGlyph *glyph = &run->glyphs[i];
        float nearest = FLUID_INFINITY;
        unsigned int match = previous_count;
        for (unsigned int j = 0; j < previous_count; ++j) {
            if (previous[j].used || !same_glyph(glyph, &previous[j].glyph)) continue;
            const float distance = fluid_abs(previous[j].pose.x - glyph->x);
            if (distance < nearest) {
                nearest = distance;
                match = j;
            }
        }
        struct Focal_FluidTextPose from = {glyph->x, glyph->place ? roll : 0, 0};
        if (match < previous_count) {
            from = previous[match].pose;
            previous[match].used = 1;
        }
        motion->tracks[i] = (struct Focal_FluidTextTrack){.glyph = *glyph, .from = from};
    }
    for (unsigned int i = 0; i < previous_count && motion->count < FOCAL_FLUID_TEXT_TRACKS; ++i) {
        if (previous[i].used || previous[i].pose.alpha < 0.005f) continue;
        motion->tracks[motion->count++] = (struct Focal_FluidTextTrack){
            previous[i].glyph, previous[i].pose, previous[i].glyph.place ? -roll : 0,
        };
    }
    const float arrived = 1;
    settle(motion, 0);
    Focal_FluidMotion_to(&motion->progress, &arrived, 0, now_ms);
    motion->moving = 1;
}

int Focal_FluidTextMotion_follow(struct Focal_FluidTextMotion *motion, double now_ms)
{
    if (!motion->moving) return 0;
    if (!Focal_FluidMotion_follow(&motion->progress, now_ms)) finish(motion);
    return motion->moving;
}
