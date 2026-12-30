#include "focal_effects_filters.h"
#include "focal_effects_fades.h"
#include "focal_layer_gl.h"
#include <string.h>

/* Camera Focal hosts link the teardown-tracked heap. Draw-only probes can
 * link the drawers without that heap because they never attach a filter. */
#if defined(__arm__) || !__STDC_HOSTED__
extern void *x70_malloc(unsigned int bytes) __attribute__((weak));
extern void x70_free(void *block) __attribute__((weak));
#else
#include <stdlib.h>
#endif

enum filter_kind { BLUR, EDGE, CORNER, FILTER_KINDS };

union filter_parameters {
    float radius;
    struct Focal_EffectsEdgeFade fade;
    struct Focal_EffectsCorner corner;
};

struct effect_layer {
    struct effect_layer *next;
    struct Focal_LayerTree *tree;
    uint32_t layer_id;
    union filter_parameters parameters;
};

static struct effect_layer *layers;
static uint8_t blur_id, corner_id;

static struct effect_layer **lookup(const struct Focal_LayerTree *tree, uint32_t id)
{
    struct effect_layer **at = &layers;
    while (*at && ((*at)->tree != tree || (*at)->layer_id != id))
        at = &(*at)->next;
    return at;
}

static void remove_effect(struct Focal_LayerTree *tree, uint32_t layer_id, uint8_t filter)
{
    if (filter != blur_id && filter != Focal_Effects_edgeFilter && filter != corner_id) return;
    struct effect_layer **at = lookup(tree, layer_id);
    if (*at) {
        struct effect_layer *old = *at;
        *at = old->next;
#if defined(__arm__) || !__STDC_HOSTED__
        x70_free(old);
#else
        free(old);
#endif
    }
}

static int set_effect(struct Focal_LayerTree *tree, uint32_t id, uint8_t filter,
                       const union filter_parameters *parameters)
{
    if (!tree || !filter) return 0;
    const uint16_t index = Focal_Layer_find(tree, id);
    if (index == FOCAL_LAYER_NONE) return -1;
    const uint8_t old_filter = tree->layers[index].model.filter;
    if (!parameters) {
        if (old_filter == filter) Focal_Layer_setFilter(tree, index, 0);
        return 0;
    }
    if (tree->filter_removed && tree->filter_removed != remove_effect) return -1;
    struct effect_layer *record = *lookup(tree, id);
    if (old_filter == filter && record) {
        if (memcmp(&record->parameters, parameters, sizeof *parameters)) {
            memcpy(&record->parameters, parameters, sizeof *parameters);
            Focal_Layer_filterChanged(tree, index);
        }
        return 0;
    }
#if defined(__arm__) || !__STDC_HOSTED__
    if (!x70_malloc || !x70_free) return -1;
    record = x70_malloc(sizeof *record);
#else
    record = malloc(sizeof *record);
#endif
    if (!record) return -1;
    record->tree = tree;
    record->layer_id = id;
    memcpy(&record->parameters, parameters, sizeof *parameters);
    tree->filter_removed = remove_effect;
    /* Replacing another effect removes its old record before publishing this one. */
    Focal_Layer_setFilter(tree, index, filter);
    record->next = layers;
    layers = record;
    return 0;
}

int Focal_Effects_foregroundBlur(struct Focal_LayerTree *tree, uint32_t id, float radius)
{
    union filter_parameters parameters;
    memset(&parameters, 0, sizeof parameters);
    parameters.radius = radius;
    return set_effect(tree, id, blur_id, radius > 0.01f ? &parameters : 0);
}

int Focal_Effects_edgeFade(struct Focal_LayerTree *tree, uint32_t id,
                          const struct Focal_EffectsEdgeFade *fade)
{
    if (!fade || !(fade->extent > 0 && fade->strength > 0 && (fade->start > 0 || fade->end > 0)))
        return set_effect(tree, id, Focal_Effects_edgeFilter, 0);
    union filter_parameters parameters;
    memset(&parameters, 0, sizeof parameters);
    parameters.fade.start = fade->start > 0 ? fade->start : 0;
    parameters.fade.end = fade->end > 0 ? fade->end : 0;
    parameters.fade.extent = fade->extent;
    parameters.fade.strength = fade->strength < 1 ? fade->strength : 1;
    parameters.fade.horizontal = fade->horizontal != 0;
    return set_effect(tree, id, Focal_Effects_edgeFilter, &parameters);
}

int Focal_Effects_cornerClip(struct Focal_LayerTree *tree, uint32_t id,
                            const struct Focal_EffectsCorner *corner)
{
    if (!corner) return set_effect(tree, id, corner_id, 0);
    union filter_parameters parameters;
    memset(&parameters, 0, sizeof parameters);
    for (unsigned int i = 0; i < 4; ++i) {
        const float radius = corner->radii[i];
        parameters.corner.radii[i] = !(radius > 0) ? 0 : radius < 4095 ? radius : 4095;
    }
    const float value = corner->exponent;
    const float exponent = value != value ? 1.0f : value < -8 ? -8 : value > 8 ? 8 : value;
    const float milli = exponent * 1000.0f;
    parameters.corner.exponent = (int)(milli + (milli < 0 ? -0.5f : 0.5f)) * 0.001f;
    return set_effect(tree, id, corner_id, &parameters);
}

int Focal_Effects_canClipCorners(void)
{
    return corner_id && Focal_Effects_drawers.corner;
}

static int begin_blur(const struct Focal_LayerGLFilterInput *input, const void *inherited,
                       struct Focal_LayerGLFilterOutput *output)
{
    (void)inherited;
    const struct effect_layer *record = *lookup(input->tree, input->layer_id);
    if (!record || !Focal_Effects_drawers.blur) return 0;
    struct Focal_EffectsBlur *blur = Focal_LayerGL_reserveFrame(input->frame->batch, sizeof *blur);
    if (!blur) return -1;
    const struct Focal_LayerGLCustomFrame *frame = input->frame;
    const float radius = record->parameters.radius;
    *blur = (struct Focal_EffectsBlur){
        .sigma_x = radius * __builtin_fabsf(frame->scale_x),
        .sigma_y = radius * __builtin_fabsf(frame->scale_y),
        .opacity = frame->opacity,
    };
    memcpy(blur->clip, input->ancestor_clip, sizeof blur->clip);
    *output = (struct Focal_LayerGLFilterOutput){
        .drawer = (uint32_t)Focal_Effects_drawers.blur, .payload_size = sizeof *blur, .payload = blur,
    };
    return 1;
}

static int begin_corner(const struct Focal_LayerGLFilterInput *input, const void *inherited,
                         struct Focal_LayerGLFilterOutput *output)
{
    (void)inherited;
    const struct effect_layer *record = *lookup(input->tree, input->layer_id);
    if (!record || !Focal_Effects_drawers.corner) return 0;
    struct Focal_LayerGLCustomFrame *frame = input->frame;
    for (unsigned int axis = 0; axis < 2; ++axis) {
        if (frame->box[axis] > frame->scissor[axis]) frame->scissor[axis] = frame->box[axis];
        if (frame->box[axis + 2] < frame->scissor[axis + 2]) frame->scissor[axis + 2] = frame->box[axis + 2];
    }
    *output = (struct Focal_LayerGLFilterOutput){
        .drawer = (uint32_t)Focal_Effects_drawers.corner,
        .payload_size = sizeof record->parameters.corner, .payload = &record->parameters.corner,
    };
    return 1;
}

static int begin_edge(const struct Focal_LayerGLFilterInput *input, const void *inherited,
                       struct Focal_LayerGLFilterOutput *output)
{
    const struct effect_layer *record = *lookup(input->tree, input->layer_id);
    if (!record) return 0;
    const struct Focal_EffectsFadeProfile *parent = inherited;
    const unsigned int count = parent ? parent->count : 0;
    struct Focal_EffectsFadeProfile *profile = Focal_LayerGL_reserveFrame(input->frame->batch,
        sizeof *profile + (count + 1u) * sizeof profile->fades[0]);
    if (!profile) return -1;
    profile->count = count + 1u;
    if (count) memcpy(profile->fades, parent->fades, count * sizeof profile->fades[0]);

    const struct Focal_EffectsEdgeFade *fade = &record->parameters.fade;
    const struct Focal_LayerGLCustomFrame *frame = input->frame;
    const float scale = fade->horizontal ? frame->scale_x : frame->scale_y;
    const float first = fade->horizontal ? frame->x : frame->y;
    const float last = first + scale * fade->extent;
    profile->fades[count] = scale >= 0 ?
        (struct Focal_EffectsFadeRamp){first, last, fade->start * scale, fade->end * scale,
            fade->strength, !fade->horizontal} :
        (struct Focal_EffectsFadeRamp){last, first, -fade->end * scale, -fade->start * scale,
            fade->strength, !fade->horizontal};
    output->state = profile;
    return 1;
}

static int rounded(float value) { return (int)(value >= 0 ? value + 0.5f : value - 0.5f); }
static int minimum(int a, int b) { return a < b ? a : b; }
static int maximum(int a, int b) { return a > b ? a : b; }

static float masked_alpha(const void *data, float x, float y)
{
    const struct Focal_EffectsFadeProfile *profile = data;
    const float point[] = {x, y};
    float alpha = 1;
    for (unsigned int i = 0; i < profile->count; ++i) {
        const struct Focal_EffectsFadeRamp *fade = &profile->fades[i];
        const float at = point[fade->axis];
        alpha *= 1 - fade->strength * Focal_Effects_fadeAmount(at - fade->first, fade->start);
        alpha *= 1 - fade->strength * Focal_Effects_fadeAmount(fade->last - at, fade->end);
    }
    return alpha;
}

static int fade_cut(const struct Focal_EffectsFadeProfile *profile, unsigned int axis, int at, int next)
{
    for (unsigned int i = 0; i < profile->count; ++i) {
        const struct Focal_EffectsFadeRamp *fade = &profile->fades[i];
        if (fade->axis != axis) continue;
        for (unsigned int j = 0; j <= 4; ++j) {
            const int start = rounded(fade->first + j * fade->start * 0.25f);
            const int end = rounded(fade->last - j * fade->end * 0.25f);
            if (fade->start > 0 && start > at && start < next) next = start;
            if (fade->end > 0 && end > at && end < next) next = end;
        }
    }
    return next;
}

static int fade_intersects(const struct Focal_EffectsFadeProfile *profile, const int box[4])
{
    for (unsigned int i = 0; i < profile->count; ++i) {
        const struct Focal_EffectsFadeRamp *fade = &profile->fades[i];
        if ((fade->start > 0 && box[fade->axis] < fade->first + fade->start) ||
            (fade->end > 0 && box[fade->axis + 2] > fade->last - fade->end)) return 1;
    }
    return 0;
}

static struct Focal_LayerGLVertex fade_vertex(const struct Focal_EffectsFadeProfile *profile,
    const struct Focal_LayerGLVertex corners[4], int x, int y, int across)
{
    const struct Focal_LayerGLVertex *first = &corners[0], *last = &corners[2];
    const float fx = (float)(x - first->x) / (last->x - first->x);
    const float fy = (float)(y - first->y) / (last->y - first->y);
    const float along = across ? fx : fy;
    struct Focal_LayerGLVertex vertex = {
        .x = (short)x, .y = (short)y,
        .u = (short)rounded(first->u + fx * (last->u - first->u)),
        .v = (short)rounded(first->v + fy * (last->v - first->v)),
    };
    for (unsigned int i = 0; i < 4; ++i) {
        float value = first->rgba[i] + along * (last->rgba[i] - first->rgba[i]);
        if (i == 3) value *= masked_alpha(profile, x, y);
        vertex.rgba[i] = (unsigned char)rounded(value);
    }
    return vertex;
}

static int split_quad(const void *state, const struct Focal_LayerGLVertex corners[4],
                      const short clip[4], int across, Focal_LayerGLQuadSink emit, void *context)
{
    const struct Focal_EffectsFadeProfile *profile = state;
    const int box[] = {maximum(corners[0].x, clip[0]), maximum(corners[0].y, clip[1]),
        minimum(corners[2].x, clip[2]), minimum(corners[2].y, clip[3])};
    if (!fade_intersects(profile, box)) return emit(context, corners);
    for (int top = box[1]; top < box[3];) {
        const int bottom = fade_cut(profile, 1, top, box[3]);
        for (int left = box[0]; left < box[2];) {
            const int right = fade_cut(profile, 0, left, box[2]);
            const struct Focal_LayerGLVertex faded[] = {
                fade_vertex(profile, corners, left, top, across),
                fade_vertex(profile, corners, right, top, across),
                fade_vertex(profile, corners, right, bottom, across),
                fade_vertex(profile, corners, left, bottom, across),
            };
            if ((faded[0].rgba[3] || faded[1].rgba[3] || faded[2].rgba[3] || faded[3].rgba[3]) &&
                emit(context, faded)) return -1;
            left = right;
        }
        top = bottom;
    }
    return 0;
}

int Focal_Effects_registerFilters(void)
{
    static const struct Focal_LayerGLFilter filters[] = {
        [BLUR] = {.begin = begin_blur, .isolate_opacity = 1},
        [EDGE] = {.begin = begin_edge, .split_quad = split_quad},
        [CORNER] = {.begin = begin_corner},
    };
    uint8_t *ids[] = {[BLUR] = &blur_id, [EDGE] = &Focal_Effects_edgeFilter, [CORNER] = &corner_id};
    for (unsigned int i = 0; i < FILTER_KINDS; ++i) {
        if (*ids[i]) continue;
        const int id = Focal_LayerGL_registerFilter(&filters[i]);
        if (id <= 0 || id > UINT8_MAX) return -1;
        *ids[i] = (uint8_t)id;
    }
    return 0;
}
