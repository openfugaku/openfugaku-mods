#include "focal_effects_filters.h"
#include "focal_effects_layout.h"
#include "../fluid_kit_internal.h"
#include "../core/FluidMath.h"
#include "GlassInternal.h"
#include "focal_gesture.h"

/* Focal composition for Fluid Kit's Morph (MIT, Copyright (c) 2026 Mikhail
 * Mogilnikov). Geometry and springs live in MorphMotion. */
enum { MORPH_Z = 8 };

struct morph_surface {
    Clay_Color fill;
    struct Focal_FluidRadii radii;
    struct Focal_FluidGlassVariants variants;
    float corner_shape;
    unsigned char glass, dark;
};

struct morph_measurement {
    unsigned int key;
    uint32_t body;
    float width, height;
    unsigned char slot, placed;
};

struct morph_match_boxes {
    struct Focal_FluidMorphBox boxes[FOCAL_FLUID_MORPH_MEASURED_MATCHES];
    uint32_t layers[FOCAL_FLUID_MORPH_MEASURED_MATCHES];
};

struct morph_match_table {
    struct morph_match_boxes slots[3];
};

struct Focal_FluidMorphSlots {
    const struct Focal_FluidMorphProps *props;
    struct morph_match_boxes *matches;
    unsigned int hidden;
};

struct morph {
    struct Focal_FluidMorphProps props;
    struct Focal_EffectsCorner corner_filter;
    unsigned char clips_corners;
    struct Focal_FluidMotion motion;
    struct morph_surface source_surface;
    struct Focal_FluidMorphBox held_target;
    struct morph_measurement measured[3];
    struct morph_match_table *matched;
    double hold_until_ms;
    unsigned int requested_key;
    int from, to, event_from, next;
    unsigned char notify_start, notify_rest, redirected;
};

static struct morph_measurement *morph_measurement(struct morph_measurement *entries, int state)
{
    for (unsigned int i = 0; i < 3; ++i)
        if (entries[i].key == (unsigned int)state + 1) return &entries[i];
    return 0;
}

/* Retain measurements for the two current endpoints and a newly requested
 * endpoint. Only these states can supply content during the next layout. */
static void morph_measurements(struct morph *morph, int requested)
{
    struct morph_measurement next[3] = {0};
    const int states[] = {requested, morph->from, morph->to};
    const unsigned int count = morph->motion.count ? 3 : 1;
    unsigned int used = 0;
    unsigned int slots = 0;
    for (unsigned int i = 0; i < count; ++i) {
        const int state = states[i];
        const struct Focal_FluidMorphBox box = morph->props.states[state].box;
        if ((!morph->matched && box.width > 0 && box.height > 0) || !morph->props.draw_state ||
            morph_measurement(next, state)) continue;
        const struct morph_measurement *previous = morph_measurement(morph->measured, state);
        struct morph_measurement *entry = &next[used++];
        if (previous) *entry = *previous;
        entry->key = (unsigned int)state + 1;
        entry->body = 0;
        if (!morph->matched) entry->slot = 0;
        if (entry->slot) slots |= 1u << (entry->slot - 1);
    }
    if (morph->matched) {
        for (unsigned int i = 0; i < used; ++i) {
            struct morph_measurement *entry = &next[i];
            if (!entry->slot) {
                for (unsigned int j = 0; j < 3; ++j) {
                    if (slots & (1u << j)) continue;
                    entry->slot = j + 1;
                    slots |= 1u << j;
                    morph->matched->slots[j] = (struct morph_match_boxes){0};
                    entry->placed = 0;
                    break;
                }
            }
            struct morph_match_boxes *parts = &morph->matched->slots[entry->slot - 1];
            for (unsigned int j = 0; j < FOCAL_FLUID_MORPH_MEASURED_MATCHES; ++j)
                parts->layers[j] = 0;
        }
    }
    for (unsigned int i = 0; i < 3; ++i) morph->measured[i] = next[i];
}

static struct morph_match_boxes *morph_measured_parts(const struct morph *morph,
                                                       const struct morph_measurement *entry)
{
    return morph->matched && entry && entry->slot ? &morph->matched->slots[entry->slot - 1] : 0;
}

static struct Focal_FluidMorphBox morph_match_box(const struct morph *morph, unsigned int index, int state)
{
    const struct Focal_FluidMorphBox *boxes = morph->props.matches[index].boxes;
    if (boxes) return boxes[state];
    if (index < FOCAL_FLUID_MORPH_MEASURED_MATCHES) {
        for (unsigned int i = 0; i < 3; ++i) {
            const struct morph_measurement *entry = &morph->measured[i];
            if (entry->key != (unsigned int)state + 1) continue;
            const struct morph_match_boxes *parts = morph_measured_parts(morph, entry);
            if (parts) return parts->boxes[index];
        }
    }
    return (struct Focal_FluidMorphBox){0};
}

static struct Focal_FluidMorphBox morph_box(const struct morph *morph, int index)
{
    struct Focal_FluidMorphBox box = morph->props.states[index].box;
    for (unsigned int i = 0; i < 3; ++i) {
        const struct morph_measurement *size = &morph->measured[i];
        if (size->key != (unsigned int)index + 1) continue;
        if (box.width <= 0) box.width = size->width;
        if (box.height <= 0) box.height = size->height;
        break;
    }
    if (box.width <= 0) box.width = 1;
    if (box.height <= 0) box.height = 1;
    return box;
}

static int morph_moving(const struct morph *morph)
{
    return morph->motion.moving || morph->hold_until_ms > 0;
}

static float morph_progress(const struct morph *morph)
{
    return fluid_min(1, fluid_max(0, morph->motion.channels[FOCAL_FLUID_MORPH_PROGRESS].position));
}

static struct morph_surface morph_surface(const struct morph *morph, int index)
{
    const struct Focal_FluidMorphState *state = &morph->props.states[index];
    const struct Focal_FluidMorphBox box = morph_box(morph, index);
    const float radius = state->glass && !state->radius ? FOCAL_FLUID_GLASS_CAPSULE : state->radius;
    const struct Focal_FluidRadii radii = state->has_corners ? state->corners :
        (struct Focal_FluidRadii){radius, radius, radius, radius};
    return (struct morph_surface){
        .fill = state->fill,
        .radii = Focal_FluidRadii_fit(radii, box.width, box.height),
        .variants = state->variants,
        .corner_shape = state->has_corner_shape ? state->corner_shape : 1,
        .glass = state->glass, .dark = state->dark,
    };
}

static struct Focal_FluidMorphContents morph_style(const struct morph *morph, float progress)
{
    return Focal_FluidMorphContents(morph_box(morph, morph->from),
                                   morph_box(morph, morph->to), progress);
}

static struct morph_surface morph_look(const struct morph *morph, float progress,
                                       const struct Focal_FluidMorphContents *style)
{
    const struct morph_surface target = morph_surface(morph, morph->to);
    if (!morph_moving(morph)) return target;
    const struct morph_surface source = morph->source_surface;
    const struct morph_surface *skin = morph->redirected || style->small == 0 ? &target : &source;
    if (!skin->glass) skin = source.glass ? &source : &target;
    struct Focal_FluidGlassVariants variants = skin->variants;
    /* The moving skin wears the material without the endpoint's press behavior. */
    variants.interactive = variants.highlight = variants.swell = variants.stretch = 0;
    return (struct morph_surface){
        .fill = Focal_Fluid_mix(source.fill, target.fill, morph->redirected ? progress : style->fill_progress),
        .radii = Focal_FluidMorphRadii(source.radii, target.radii,
            morph->motion.channels[FOCAL_FLUID_MORPH_WIDTH].position,
            morph->motion.channels[FOCAL_FLUID_MORPH_HEIGHT].position,
            style->corner_progress),
        .corner_shape = Focal_FluidMorphCornerShape(
            source.corner_shape, target.corner_shape, style->corner_progress),
        .variants = variants,
        .glass = source.glass || target.glass,
        .dark = skin->dark,
    };
}

static int morph_clips_corners(const struct Focal_FluidMorphProps *props,
                               const struct morph_surface *look)
{
    if (!Focal_Effects_canClipCorners()) return 0;
    if (look->glass && Focal__FluidGlassGroup_acceptsPane(Focal__FluidGlass_depth())) return 0;
    for (unsigned int i = 0; i < props->state_count; ++i)
        if (props->states[i].has_corner_shape) return 1;
    return 0;
}

static void morph_sync(struct morph *morph, int to)
{
    const struct Focal_FluidMorphProps *props = &morph->props;
    const struct Focal_FluidMorphBox box = morph_box(morph, to);
    float target[FOCAL_FLUID_MORPH_CHANNELS];
    Focal_FluidMorphTarget(box, 1, target);
    const int first = !morph->motion.count;
    if (first || props->immediate || (Focal_accessibility() & FOCAL_REDUCED_MOTION)) {
        if (!first && morph->to != to) {
            morph->event_from = morph_moving(morph) ? -1 : morph->to;
            morph->notify_start = morph->notify_rest = 1;
        }
        const struct Focal_FluidSpringSet springs = Focal_FluidMorphSprings(1, props->grow);
        Focal_FluidMotion_init(&morph->motion, target, FOCAL_FLUID_MORPH_CHANNELS,
                              &springs, 0.25f, 0, morph);
        Focal_FluidMotion_setPrecision(&morph->motion, FOCAL_FLUID_MORPH_PROGRESS, 0.002f);
        morph->from = morph->to = to;
        morph->source_surface = morph_surface(morph, to);
        morph->hold_until_ms = 0;
        morph->redirected = 0;
        return;
    }
    if (morph->to == to) {
        if (morph->hold_until_ms) {
            morph->held_target = box;
            return;
        }
        /* A destination box can move during a flight, for example on resize. */
        for (unsigned int i = 0; i < FOCAL_FLUID_MORPH_PROGRESS; ++i) {
            if (target[i] != morph->motion.channels[i].goal) {
                if (!morph_moving(morph)) {
                    morph->from = to;
                    morph->source_surface = morph_surface(morph, to);
                }
                Focal_FluidMotion_retarget(&morph->motion, target, Focal_nowMs());
                break;
            }
        }
        return;
    }

    const double frame_ms = Focal_nowMs();
    const double requested_ms = props->requested_at_ms > 0 && props->requested_at_ms <= frame_ms ?
        props->requested_at_ms : frame_ms;
    /* Input can precede this layout by a frame. Read the state and speed at
     * the request, then the new flight as the frame being drawn shows it. */
    Focal_FluidMotion_follow(&morph->motion, requested_ms);
    const struct Focal_FluidMotionChannel *progress = &morph->motion.channels[FOCAL_FLUID_MORPH_PROGRESS];
    const int underway = morph_moving(morph);
    const int reversing = underway && !morph->redirected && morph->from == to;
    const float p = morph_progress(morph);
    const float area = morph->motion.channels[FOCAL_FLUID_MORPH_WIDTH].position *
                       morph->motion.channels[FOCAL_FLUID_MORPH_HEIGHT].position;
    const int grow = box.width * box.height >= area;
    const struct Focal_FluidSpringSet springs =
        Focal_FluidMorphSprings(grow, grow ? props->grow : props->shrink);
    const struct Focal_FluidMorphContents style = morph_style(morph, p);
    const struct morph_surface previous = morph_look(morph, p, &style);
    const int from = underway && p < 0.5f && !reversing ? morph->from : morph->to;
    morph->event_from = underway && !reversing ? -1 : morph->to;
    morph->from = from;
    morph->to = to;
    morph->redirected = underway && !reversing;
    morph->source_surface = morph->redirected ? previous : morph_surface(morph, from);
    {
        /* The progress starts over, or turns around where it is. */
        float from[FOCAL_FLUID_MORPH_CHANNELS] = {0}, speed[FOCAL_FLUID_MORPH_CHANNELS] = {0};
        static const unsigned char only_progress[FOCAL_FLUID_MORPH_CHANNELS] = {
            [FOCAL_FLUID_MORPH_PROGRESS] = 1,
        };
        from[FOCAL_FLUID_MORPH_PROGRESS] = reversing ? 1 - p : 0;
        speed[FOCAL_FLUID_MORPH_PROGRESS] = reversing ? -progress->velocity : 0;
        Focal_FluidMotion_jump(&morph->motion, from, only_progress, speed);
    }
    const double now_ms = requested_ms;
    morph->hold_until_ms = 0;
    if (!underway && !grow) {
        morph->hold_until_ms = now_ms + Focal_FluidMorphShrinkHoldMs(&springs);
        morph->held_target = box;
        for (unsigned int i = 0; i < FOCAL_FLUID_MORPH_PROGRESS; ++i)
            target[i] = morph->motion.channels[i].position;
    }
    Focal_FluidMotion_to(&morph->motion, target, &springs, now_ms);
    Focal_FluidMotion_follow(&morph->motion, frame_ms);
    morph->notify_start = morph->notify_rest = 1;
}

static int morph_advance(struct morph *morph, double now_ms)
{
    const struct Focal_FluidMorphProps *props = &morph->props;
    if (morph->notify_start) {
        morph->notify_start = 0;
        if (props->on_start) props->on_start(props->context, morph->to, morph->event_from);
    }
    if (morph->hold_until_ms && now_ms >= morph->hold_until_ms) {
        float target[FOCAL_FLUID_MORPH_CHANNELS];
        Focal_FluidMorphTarget(morph->held_target, 1, target);
        /* The held box starts for its target at the time its hold ended. */
        Focal_FluidMotion_retarget(&morph->motion, target, morph->hold_until_ms);
        morph->hold_until_ms = 0;
    }
    Focal_FluidMotion_follow(&morph->motion, now_ms);
    const int moving = morph_moving(morph);
    if (props->on_progress && morph->notify_rest)
        props->on_progress(props->context, morph_progress(morph), morph->to, morph->event_from);
    if (!moving && morph->notify_rest) {
        morph->notify_rest = 0;
        if (props->on_rest) props->on_rest(props->context, morph->to);
    }
    Focal_relayout(morph);
    return moving;
}

static int morph_place(void *context, uint16_t layer, double now_ms)
{
    struct morph *morph = context;
    (void)now_ms;
    Focal_Effects_cornerClip(Focal_layerTree(), Focal_layerId(layer),
        morph->clips_corners ? &morph->corner_filter : 0);
    int changed = 0;
    for (unsigned int i = 0; i < 3; ++i) {
        struct morph_measurement *size = &morph->measured[i];
        if (!size->body || Focal_Layer_index(size->body) == FOCAL_LAYER_NONE) continue;
        Clay_BoundingBox box;
        /* Measure in the body's own space, independent of animated scale. */
        Focal_Layer_boundsIn(size->body, size->body, &box);
        const float width = fluid_max(1, box.width), height = fluid_max(1, box.height);
        if (!size->placed || fluid_abs(width - size->width) > 0.125f ||
            fluid_abs(height - size->height) > 0.125f) {
            size->width = width;
            size->height = height;
            size->placed = 1;
            changed = 1;
        }
        struct morph_match_boxes *parts = morph_measured_parts(morph, size);
        if (!parts) continue;
        for (unsigned int j = 0; j < FOCAL_FLUID_MORPH_MEASURED_MATCHES; ++j) {
            Clay_BoundingBox bounds = {0};
            if (parts->layers[j]) Focal_Layer_boundsIn(parts->layers[j], size->body, &bounds);
            const struct Focal_FluidMorphBox previous = parts->boxes[j];
            if (fluid_abs(bounds.x - previous.x) > 0.125f || fluid_abs(bounds.y - previous.y) > 0.125f ||
                fluid_abs(bounds.width - previous.width) > 0.125f ||
                fluid_abs(bounds.height - previous.height) > 0.125f) {
                parts->boxes[j] = (struct Focal_FluidMorphBox){bounds.x, bounds.y, bounds.width, bounds.height};
                changed = 1;
            }
        }
    }
    if (changed) Focal_relayout(morph);
    return 0;
}

static int morph_can_request(const struct morph *morph, int to)
{
    return morph->props.on_request && to >= 0 && (unsigned int)to < morph->props.state_count &&
        to != morph->to;
}

static int morph_request(struct morph *morph, int to)
{
    if (!morph_can_request(morph, to)) return 0;
    morph->props.on_request(morph->props.context, to);
    return 1;
}

static int morph_tap(void *context, const struct Focal_Gesture *gesture)
{
    struct morph *morph = context;
    if (gesture->phase == FOCAL_GESTURE_SHOULD_RECEIVE) return morph_can_request(morph, morph->next);
    return gesture->phase == FOCAL_GESTURE_RECOGNIZED && morph_request(morph, morph->next);
}

static int morph_event(void *context, uint16_t layer, const struct Focal_Event *event)
{
    struct morph *morph = context;
    (void)layer;
    if (event->kind == FOCAL_BACK) return morph_request(morph, morph->props.back_state);
    if (event->kind == FOCAL_ACTIVATE) return morph_request(morph, morph->next);
    return 0;
}

static int morph_match_visibility(void *context, uint16_t layer, double now_ms)
{
    (void)now_ms;
    Focal_setLayerOpacity(layer, context ? 0 : 1);
    return 0;
}

void Focal_FluidMorph_markMatch(struct Focal_FluidMorphSlots *slots,
                               unsigned int match, Clay_ElementId layer)
{
    if (!slots || !slots->matches || match >= FOCAL_FLUID_MORPH_MEASURED_MATCHES ||
        match >= slots->props->match_count || slots->props->matches[match].boxes) return;
    slots->matches->layers[match] = layer.id;
    const int hidden = (slots->hidden & (1u << match)) != 0;
    Focal_own(layer.id, 0, 0, morph_match_visibility, (void *)(uintptr_t)hidden);
}

struct morph_body_style { float opacity, scale, blur; };

static int morph_body_place(void *context, uint16_t layer, double now_ms)
{
    const struct morph_body_style *style = context;
    (void)now_ms;
    Focal_setLayerOpacity(layer, style->opacity);
    Focal_setLayerScale(layer, style->scale, style->scale);
    Focal_Effects_foregroundBlur(Focal_layerTree(), Focal_layerId(layer), style->blur > 0.33f ? style->blur : 0);
    return 0;
}

static void morph_body(struct morph *morph, int index, struct Focal_FluidMorphBox shape,
                       struct morph_body_style appearance, int anchored,
                       int interactive, unsigned int hidden_parts)
{
    const int hidden = appearance.opacity <= 0.01f;
    struct morph_measurement *measurement = morph_measurement(morph->measured, index);
    if (!morph->props.draw_state || (hidden && !measurement)) return;
    const struct Focal_FluidMorphBox box = morph_box(morph, index);
    const struct Focal_FluidMorphBox declared = morph->props.states[index].box;
    FOCAL_KEYED(index) FOCAL_COMPONENT(MorphBody) {
        struct morph_body_style *style = FOCAL_STATE(struct morph_body_style);
        if (!style) return;
        if (hidden) appearance.opacity = 0;
        *style = appearance;
        const float x = hidden ? shape.width + 1 :
            anchored ? box.x - shape.x : (shape.width - box.width) * 0.5f;
        const float y = anchored ? box.y - shape.y : (shape.height - box.height) * 0.5f;
        const Clay_ElementId id = FOCAL_ID("body");
        if (measurement) measurement->body = id.id;
        FOCAL_LAYER(id, .layout = {.sizing = {
            measurement && declared.width <= 0 ? CLAY_SIZING_FIT(1) : CLAY_SIZING_FIXED(box.width),
            measurement && declared.height <= 0 ? CLAY_SIZING_FIT(1) : CLAY_SIZING_FIXED(box.height)}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = MORPH_Z + 1,
                .offset = {x, y},
                .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH},
            .interactive = interactive && !hidden) {
            struct Focal_FluidMorphSlots slots = {
                .props = &morph->props, .matches = morph_measured_parts(morph, measurement),
                .hidden = hidden_parts,
            };
            morph->props.draw_state(morph->props.context, index, &slots);
        }
        Focal_own(id.id, 0, 0, morph_body_place, style);
    }
}

static void morph_match(const struct morph *morph, unsigned int match, int state,
                        struct Focal_FluidMorphBox endpoint, struct Focal_FluidMorphBox box,
                        float alpha, int z)
{
    if (alpha <= 0.01f || box.width <= 0 || box.height <= 0 ||
        endpoint.width <= 0 || endpoint.height <= 0) return;
    FOCAL_KEYED(state) FOCAL_COMPONENT(MorphPart) {
        struct morph_body_style *style = FOCAL_STATE(struct morph_body_style);
        if (!style) return;
        *style = (struct morph_body_style){.opacity = alpha, .scale = box.width / endpoint.width};
        const Clay_ElementId id = FOCAL_ID("part");
        FOCAL_LAYER(id, .layout = {.sizing = {CLAY_SIZING_FIXED(endpoint.width), CLAY_SIZING_FIXED(endpoint.height)}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                .offset = {box.x + (box.width - endpoint.width) * 0.5f,
                           box.y + (box.height - endpoint.height) * 0.5f},
                .zIndex = z, .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH}) {
            morph->props.draw_match(morph->props.context, match, state);
        }
        Focal_own(id.id, 0, 0, morph_body_place, style);
    }
}

static unsigned int morph_shared_parts(const struct morph *morph)
{
    unsigned int mask = 0;
    if (!morph->matched) return mask;
    for (unsigned int i = 0; i < morph->props.match_count && i < FOCAL_FLUID_MORPH_MEASURED_MATCHES; ++i) {
        if (morph->props.matches[i].boxes) continue;
        const struct Focal_FluidMorphBox from = morph_match_box(morph, i, morph->from);
        const struct Focal_FluidMorphBox to = morph_match_box(morph, i, morph->to);
        if (from.width > 0 && from.height > 0 && to.width > 0 && to.height > 0)
            mask |= 1u << i;
    }
    return mask;
}

static void morph_content(struct morph *morph, struct Focal_FluidMorphBox shape, float progress,
                          const struct Focal_FluidMorphContents *style)
{
    const struct Focal_FluidMorphProps *props = &morph->props;
    const int flying = morph_moving(morph) && morph->from != morph->to;
    const unsigned int shared = flying ? morph_shared_parts(morph) : 0;
    if (flying) {
        const struct morph_body_style from = {style->opacity[0], style->scale[0], style->blur[0]};
        const struct morph_body_style to = {style->opacity[1], style->scale[1], style->blur[1]};
        morph_body(morph, morph->from, shape, from, style->small == 0, 0, shared);
        morph_body(morph, morph->to, shape, to, style->small == 1, 1, shared);
    } else {
        morph_body(morph, morph->to, shape, (struct morph_body_style){.opacity = 1, .scale = 1}, 0, 1, 0);
    }
    if (!props->matches || !props->draw_match) return;
    for (unsigned int i = 0; i < props->match_count; ++i) {
        if (!props->matches[i].boxes &&
            (i >= FOCAL_FLUID_MORPH_MEASURED_MATCHES || !(shared & (1u << i)))) continue;
        const struct Focal_FluidMorphBox to = morph_match_box(morph, i, morph->to);
        /* Each match's parts are keyed by the match, then by the state. */
        FOCAL_KEYED(i) if (flying) {
            const struct Focal_FluidMorphBox from = morph_match_box(morph, i, morph->from);
            const struct Focal_FluidMorphParts part = Focal_FluidMorphParts(
                morph_box(morph, morph->from), morph_box(morph, morph->to),
                from, to, shape, progress);
            morph_match(morph, i, morph->to, to, part.box[1], part.opacity[1], MORPH_Z + 2);
            morph_match(morph, i, morph->from, from, part.box[0], part.opacity[0], MORPH_Z + 3);
        } else morph_match(morph, i, morph->to, to, to, 1, MORPH_Z + 2);
    }
}

void Focal_FluidMorph(struct Focal_FluidMorphProps props)
{
    if (!props.states || !props.state_count) return;
    FOCAL_COMPONENT(FluidMorph) {
        struct morph *morph = FOCAL_STATE(struct morph);
        if (!morph) return;
        const int to = props.state >= 0 && (unsigned int)props.state < props.state_count ? props.state : 0;
        const int resized = morph->motion.count && ((unsigned int)morph->to >= props.state_count ||
                            (unsigned int)morph->from >= props.state_count);
        morph->props = props;
        /* The shape and its contents are laid out from the springs, so each
         * layout reads them for the frame it prepares. */
        Focal_FluidMotion_attach(&morph->motion, FOCAL_ID("shape").id, 0, 0);
        morph->matched = 0;
        for (unsigned int i = 0; props.matches && props.draw_match && props.draw_state &&
             i < props.match_count && i < FOCAL_FLUID_MORPH_MEASURED_MATCHES; ++i) {
            if (props.matches[i].boxes) continue;
            FOCAL_KEYED("measured matches") morph->matched = FOCAL_STATE(struct morph_match_table);
            break;
        }
        if (resized) {
            Focal_FluidMotion_release(&morph->motion);
            morph->hold_until_ms = 0;
            morph->notify_start = morph->notify_rest = 0;
        }
        morph_measurements(morph, to);
        struct morph_measurement *destination = morph_measurement(morph->measured, to);
        const unsigned int requested_key = (unsigned int)to + 1;
        /* An inactive state may have changed since it was last drawn. Wait
         * for fresh bounds before leaving a resting shape. */
        if (destination && morph->requested_key != requested_key &&
            to != morph->to && !morph_moving(morph)) {
            destination->placed = 0;
        }
        morph->requested_key = requested_key;
        const struct Focal_FluidMorphBox declared = props.states[to].box;
        const int pending = destination && !destination->placed &&
            (morph->motion.count || declared.width <= 0 || declared.height <= 0);
        if (!pending) morph_sync(morph, to);
        /* Group contours and content are declared from these spring values.
         * Read them before layout so this frame never measures the prior pose. */
        if (morph_moving(morph) || morph->notify_start || morph->notify_rest)
            (void)morph_advance(morph, Focal_nowMs());
        const int ready = morph->motion.count != 0;
        morph->next = ready ? props.states[morph->to].next : -1;
        const float progress = morph_progress(morph);
        const struct Focal_FluidMorphContents style = ready ?
            morph_style(morph, progress) : (struct Focal_FluidMorphContents){0};
        const struct morph_surface look = ready ?
            morph_look(morph, progress, &style) : (struct morph_surface){0};
        struct Focal_FluidGlassLook blended_glass;
        const struct Focal_FluidGlassLook *resolved_glass = 0;
        const int flat_glass = look.glass && Focal__FluidGlass_isFlat();
        if (ready && look.glass && !flat_glass && morph_moving(morph) &&
            !Focal__FluidGlassGroup_acceptsPane(Focal__FluidGlass_depth())) {
            const struct morph_surface source = morph->source_surface;
            const struct morph_surface target = morph_surface(morph, morph->to);
            if (source.glass && target.glass) {
                const struct morph_surface *small = style.small ? &target : &source;
                const struct morph_surface *big = style.small ? &source : &target;
                struct Focal_FluidGlassLook small_look, big_look;
                Focal_FluidGlassVariants_resolve(&small->variants, small->dark, &small_look);
                Focal_FluidGlassVariants_resolve(&big->variants, big->dark, &big_look);
                blended_glass = Focal_FluidGlassLook_mix(&small_look, &big_look,
                    style.fill_progress, &big_look);
                resolved_glass = &blended_glass;
            }
        }
        const int shaped = ready && !flat_glass && morph_clips_corners(&props, &look);
        const Clay_CornerRadius fitted = Focal__Fluid_cornerRadius(look.radii);
        const Clay_CornerRadius corners = shaped || flat_glass ? (Clay_CornerRadius){0} : fitted;
        morph->clips_corners = shaped;
        morph->corner_filter = (struct Focal_EffectsCorner){
            {fitted.topLeft, fitted.topRight, fitted.bottomLeft, fitted.bottomRight}, look.corner_shape};
        const float width = ready ?
            fluid_max(1, morph->motion.channels[FOCAL_FLUID_MORPH_WIDTH].position) : 1;
        const float height = ready ?
            fluid_max(1, morph->motion.channels[FOCAL_FLUID_MORPH_HEIGHT].position) : 1;
        const struct Focal_FluidMorphBox shape = {
            ready ? morph->motion.channels[FOCAL_FLUID_MORPH_X].position - width * 0.5f : 0,
            ready ? morph->motion.channels[FOCAL_FLUID_MORPH_Y].position - height * 0.5f : 0,
            width, height,
        };
        const Clay_ElementId id = FOCAL_ID("shape");
        CLAY(FOCAL_ID("footprint"), {.layout = {
            .sizing = {CLAY_SIZING_FIXED(props.width), CLAY_SIZING_FIXED(props.height)}}}) {
            FOCAL_LAYER(id,
                .layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIXED(height)}},
                .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {shape.x, shape.y}, .zIndex = MORPH_Z},
                .backgroundColor = look.glass ? (Clay_Color){0} : look.fill,
                .cornerRadius = corners,
                .clip = {.horizontal = true, .vertical = true},
                .interactive = ready,
                .focusable = ready && (morph_can_request(morph, morph->next) ||
                                       morph_can_request(morph, props.back_state))) {
                if (look.glass) {
                    FOCAL_FLUID_GLASS("glass", .width = width, .height = height,
                        .variants = look.variants,
                        .resolved_look = resolved_glass,
                        .has_corners = 1, .corners = shaped ? (struct Focal_FluidRadii){0} : look.radii,
                        .dark = look.dark) {
                        if (!flat_glass && look.fill.a > 0 && !(Focal_accessibility() & FOCAL_FORCED_COLORS)) {
                            CLAY(FOCAL_ID("coat"), {
                                .layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIXED(height)}},
                                .backgroundColor = look.fill, .cornerRadius = corners,
                            }) {}
                        }
                    }
                }
                if (ready) morph_content(morph, shape, progress, &style);
                if (pending && !destination->body)
                    morph_body(morph, to, shape, (struct morph_body_style){.scale = 1}, 0, 0, 0);
            }
        }
        Focal_own(id.id, morph_event, 0, morph_place, morph);
        Focal_Gesture_attach(id.id, FOCAL_GESTURE_TAP, 0, morph_tap, morph);
    }
}
