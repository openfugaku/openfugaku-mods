#include "Dial.h"
#include "ChangedDot.h"
#include "components_internal.h"
#include "focal_components.h"
#include "focal_gesture.h"
#include "dial_motion.h"
#include "fm_focal_host.h"
#include "focal_ui.h"
#include "x70_icons.h"

#include <string.h>

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize ("O2")
#endif

static Clay_Color alpha(Clay_Color color, float amount)
{
    color.a = (uint8_t)((float)color.a * amount + 0.5f);
    return color;
}

static float magnitude(float value)
{
    return value < 0.0f ? -value : value;
}

/* The dial in motion, in steps (dial_motion.h). The scale is laid out
 * around one step, `center`, into a layer wider than the well; motion moves
 * that layer, and the scale is laid out again only when the step it is laid
 * out around or the dial's look changes (dial_needs_layout). */
struct dial_state {
    struct Focal_DialProps props;
    struct Focal__DialMotion motion;
    float spacing;
    uint32_t model, committed;
    uint32_t window_id, scale_id;
    /* center: the step the next pass lays the scale out around; laid and
     * laid_active: as the last pass laid it out. */
    int16_t center, laid;
    /* answering: the next pass shows the model's answer to a step this dial
     * chose, which may differ from it (a model that rounds). */
    uint8_t answering, shown, laid_active;
};

static void read_label(const struct Focal_DialProps *props, unsigned int index,
                       struct Focal_ResolvedArtwork *out)
{
    memset(out, 0, sizeof *out);
    if (props->source && props->source->label)
        props->source->label(props->context, props->item, index, out);
    const struct Focal_Theme *theme = Focal_theme();
    if (theme && out->kind == FOCAL_ARTWORK_CAPTION)
        Focal_Material_textCase(theme->material, out->text.utf8);
}

unsigned int Focal_Dial_spacing(const struct Focal_DialStyle *style,
                                const struct Focal_DialProps *props)
{
    if (props->name && props->name[0]) {
        if (props->count <= style->named_count_wide) return style->named_spacing_wide;
        if (props->count <= style->named_count_medium) return style->named_spacing_medium;
        return style->named_spacing_dense;
    }
    unsigned int spacing = style->unnamed_spacing;
    for (unsigned int i = 0; i < props->count; ++i) {
        struct Focal_ResolvedArtwork label;
        read_label(props, i, &label);
        if (label.kind != FOCAL_ARTWORK_CAPTION) continue;
        const unsigned int candidate = (unsigned int)strlen(label.text.utf8) * 13u + 10u;
        if (candidate > spacing) spacing = candidate;
    }
    return spacing;
}

unsigned int Focal_Dial_major(const struct Focal_DialStyle *style,
                              const struct Focal_DialProps *props)
{
    if (!props->name || !props->name[0]) return 1;
    const unsigned int spacing = Focal_Dial_spacing(style, props);
    if (spacing >= style->named_spacing_wide) return style->major_wide;
    if (spacing >= style->named_spacing_medium) return style->major_medium;
    return style->major_dense;
}

/* ---- Motion ------------------------------------------------------------ */

static int dial_moving(const struct dial_state *state)
{
    return state->motion.phase != FOCAL_DIAL_IDLE;
}

/* Chosen by this dial's own touch, not sliding to a value set elsewhere. */
static int dial_active(const struct dial_state *state)
{
    return dial_moving(state) && !state->motion.gliding;
}

static float dial_position(const struct dial_state *state)
{
    return dial_moving(state) ? state->motion.position : (float)state->props.current;
}

static void choose(struct dial_state *state, unsigned int step)
{
    if (step == state->committed) return;
    state->committed = step;
    state->answering = 1;
    if (state->props.delegate && state->props.delegate->chosen)
        state->props.delegate->chosen(state->props.context, state->props.item, step);
}

static void touched(const struct dial_state *state)
{
    if (state->props.delegate && state->props.delegate->touched)
        state->props.delegate->touched(state->props.context, state->props.item);
}

static int rounded_step(float position)
{
    return (int)(position + (position < 0.0f ? -0.5f : 0.5f));
}

/* Where the scale laid out around `laid` sits for the dial's position. */
static float scale_offset(const struct dial_state *state)
{
    return ((float)state->laid - dial_position(state)) * state->spacing;
}

/* Shows the dial's position: moves the scale's layer, and lays the scale
 * out again only when the position has gone 0.7 of a step past the step it
 * was laid out around (the held step's reach, dial_motion.h) or the dial's
 * look changes (a touch began or the dial came to rest). */
static void recenter(struct dial_state *state)
{
    const float position = dial_position(state);
    const float away = position - (float)state->center;
    if (!dial_moving(state)) state->center = (int16_t)state->props.current;
    else if (away > 0.7f || away < -0.7f) state->center = (int16_t)rounded_step(position);
}

static int relayout_step(void *context)
{
    Focal_relayout(context);
    return 0;
}

/* 1 when the scale must be laid out again around the dial's position. */
static int dial_needs_layout(struct dial_state *state)
{
    recenter(state);
    return state->center != state->laid || dial_active(state) != state->laid_active;
}

static void place_scale(const struct dial_state *state)
{
    const uint16_t scale = Focal_Layer_index(state->scale_id);
    if (scale != FOCAL_LAYER_NONE) Focal_setLayerPosition(scale, scale_offset(state), 0.0f);
}

/* The position's animation, on the scale window: the scale's layer is
 * bound to it, so the draw moves the scale while the position flies. */
enum { POSITION_CHANNEL = 0 };

/* Drive the scale's position from the position channel, around the step the
 * scale was laid out around. */
static void bind_scale(const struct dial_state *state, uint16_t window)
{
    (void)Focal_animationBind(window, POSITION_CHANNEL, state->scale_id,
                              FOCAL_ANIMATE_POSITION_X, (float)state->laid * state->spacing,
                              -state->spacing, 1.0f, 0.0f);
}

/* Give the table the flight the motion asked for. The owner runs each frame
 * it moves (FOCAL_FLIGHT_FOLLOWED) to move the held step and lay the scale
 * out again; a refused flight ends where it would have rested. */
static void hand_over(struct dial_state *state, uint16_t window)
{
    struct Focal_Flight flight;
    if (!Focal__DialMotion_takeFlight(&state->motion, &flight)) return;
    flight.flags |= FOCAL_FLIGHT_FOLLOWED;
    if (Focal_animate(window, POSITION_CHANNEL, &flight) == 0) bind_scale(state, window);
    else Focal__DialMotion_refused(&state->motion);
}

/* Stop a flying position where the draw shows it: a finger takes it there. */
static void halt(struct dial_state *state)
{
    const uint16_t window = Focal_Layer_index(state->window_id);
    float value = state->motion.position;
    if (window != FOCAL_LAYER_NONE &&
        (state->motion.phase == FOCAL_DIAL_COASTING || state->motion.phase == FOCAL_DIAL_SETTLING))
        (void)Focal_animationStop(window, POSITION_CHANNEL, &value, 0);
    Focal__DialMotion_grab(&state->motion, value);
}

/* Motion: once a frame while the position flies, when its flight ends, and
 * after input. Follow what the draw shows; a record at rest goes. */
static int move(void *context, uint16_t layer, double now_ms)
{
    struct dial_state *state = context;
    struct Focal_AnimationValue value;
    (void)now_ms;
    if (!dial_moving(state)) return 0;
    const int recorded = Focal_animationValue(layer, POSITION_CHANNEL, &value);
    if (!Focal__DialMotion_shown(&state->motion, recorded ? &value : 0) && recorded &&
        value.phase == FOCAL_ANIMATION_REST)
        Focal_animationRemove(layer, POSITION_CHANNEL);
    hand_over(state, layer);
    if (!state->motion.gliding) choose(state, Focal__DialMotion_step(&state->motion));
    /* A motion callback never lays out: work on the next frame, which runs
     * before that frame's layout, asks for it. */
    if (dial_needs_layout(state)) Focal_work(state, FM_FOCAL_CHANGE_FRAME, relayout_step);
    else place_scale(state);
    return 0;
}

/* After a pass declares the dial: a motion begun in it (a value set from
 * elsewhere) starts moving. */
static int place(void *context, uint16_t layer, double now_ms)
{
    struct dial_state *state = context;
    (void)now_ms;
    if (dial_moving(state)) Focal_startMotion(layer);
    return 0;
}

static void start_motion(struct dial_state *state)
{
    const uint16_t window = Focal_Layer_index(state->window_id);
    if (window != FOCAL_LAYER_NONE) Focal_startMotion(window);
    if (dial_needs_layout(state)) Focal_relayout(state);
    else place_scale(state);
}

/* A finger down stops the dial where it shows; a tap steps
 * once toward the side it touched. */
static int tapped(void *context, const struct Focal_Gesture *gesture)
{
    struct dial_state *state = context;
    if (gesture->phase != FOCAL_GESTURE_RECOGNIZED) return 1;
    const int moving = dial_moving(state);
    const unsigned int current = moving ?
        Focal__DialMotion_step(&state->motion) : state->props.current;
    unsigned int step = current;
    if (gesture->local_x > state->props.width / 2.0f) {
        if (current + 1u < state->props.count) step = current + 1u;
    } else if (current) step = current - 1u;
    if (!moving) {
        /* At rest the value is the model's, whatever was asked for last. */
        Focal__DialMotion_rest(&state->motion, current, state->props.count);
        state->committed = current;
    }
    Focal__DialMotion_glide(&state->motion, step, gesture->time_ms, moving);
    choose(state, step);
    start_motion(state);
    return 1;
}

static int panned(void *context, const struct Focal_Gesture *gesture)
{
    struct dial_state *state = context;
    const struct Focal_DialProps *props = &state->props;
    switch (gesture->phase) {
    case FOCAL_GESTURE_SHOULD_RECEIVE:
        touched(state);
        if (dial_moving(state)) {
            halt(state);
            state->committed = Focal__DialMotion_step(&state->motion);
        }
        return 1;
    case FOCAL_GESTURE_SHOULD_BEGIN:
        return magnitude(gesture->translation_x) > magnitude(gesture->translation_y);
    case FOCAL_GESTURE_BEGAN:
        if (!dial_moving(state)) {
            Focal__DialMotion_rest(&state->motion, props->current, props->count);
            state->committed = props->current;
        }
        halt(state);
        Focal__DialMotion_beginDrag(&state->motion);
        /* fall through */
    case FOCAL_GESTURE_CHANGED:
        /* The scale keeps the place the finger touched down on under it. */
        Focal__DialMotion_drag(&state->motion, gesture->x - gesture->start_x, state->spacing);
        break;
    case FOCAL_GESTURE_ENDED:
        /* The finger's last report can arrive with the lift. */
        Focal__DialMotion_drag(&state->motion, gesture->x - gesture->start_x, state->spacing);
        Focal__DialMotion_release(&state->motion, gesture->velocity_x, state->spacing,
                                  gesture->time_ms);
        break;
    case FOCAL_GESTURE_CANCELED:
        Focal__DialMotion_settle(&state->motion, gesture->time_ms, 0);
        break;
    default:
        return 0;
    }
    choose(state, Focal__DialMotion_step(&state->motion));
    start_motion(state);
    return 1;
}

static void artwork(const struct Focal_ResolvedArtwork *resolved, unsigned int height,
                    Clay_Color ink, unsigned int font)
{
    Focal_Artwork((struct Focal_ArtworkProps){
        .artwork = resolved, .height = height, .color = ink, .font = font,
    });
}

static void dial_label(const struct Focal_DialProps *props, unsigned int index,
                       const struct Focal_DialStyle *style, float x, float bottom,
                       Clay_Color ink, unsigned int height, unsigned int font)
{
    struct Focal_ResolvedArtwork label;
    read_label(props, index, &label);
    CLAY(FOCAL_IDI("label", index), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(style->label_width),
                              CLAY_SIZING_FIT(0)},
                   .childAlignment = {.x = CLAY_ALIGN_X_CENTER}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
            .attachPoints = {.element = CLAY_ATTACH_POINT_CENTER_BOTTOM,
                             .parent = CLAY_ATTACH_POINT_LEFT_TOP},
            .offset = {.x = x, .y = bottom},
            .clipTo = CLAY_CLIP_TO_ATTACHED_PARENT},
    }) {
        artwork(&label, height, ink, font);
    }
}

static float edge_alpha(float x, float width, unsigned int fade)
{
    const float edge = x < width - x ? x : width - x;
    if (edge <= 0.0f) return 0.0f;
    return edge < (float)fade ? edge / (float)fade : 1.0f;
}

/* How far in from the side a rounded corner of `radius` starts, `above`
 * pixels over the bottom edge. */
static float corner_inset(float radius, float above)
{
    if (above >= radius) return 0.0f;
    const float down = radius - above;
    const float square = radius * radius - down * down;
    float root = radius;
    for (unsigned int i = 0; i < 6u; ++i) root = 0.5f * (root + square / root);
    return radius - root;
}

#define TRACK_STOPS 8u

/* The strip's color `x` pixels along a strip `width` wide. */
static Clay_Color track_color(const Clay_Color *stops, unsigned int count,
                              float x, float width)
{
    float at = width > 0.0f ? x / width * (float)(count - 1u) : 0.0f;
    if (at < 0.0f) at = 0.0f;
    unsigned int low = (unsigned int)at;
    if (low >= count - 1u) low = count - 2u;
    const float amount = at - (float)low;
    const Clay_Color a = stops[low], b = stops[low + 1u];
    return (Clay_Color){a.r + (b.r - a.r) * amount, a.g + (b.g - a.g) * amount,
                        a.b + (b.b - a.b) * amount, a.a + (b.a - a.a) * amount};
}

/* One blended piece of the strip from `from` to `to`, `above` pixels over
 * the dial's bottom edge. */
static void track_piece(uint32_t index, const Clay_Color *stops, unsigned int count,
                        float width, float from, float to, float above, float height)
{
    const struct Focal_LayerGradient gradient = {
        .from = track_color(stops, count, from, width),
        .to = track_color(stops, count, to, width),
        .across = 1,
    };
    CLAY(FOCAL_IDI("track color", index), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(to - from), CLAY_SIZING_FIXED(height)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
            .attachPoints = {.element = CLAY_ATTACH_POINT_LEFT_BOTTOM,
                             .parent = CLAY_ATTACH_POINT_LEFT_BOTTOM},
            .offset = {.x = from, .y = -above}},
        .custom = {.customData = Focal_LayerLayout_gradientCopy(&gradient)},
    }) {}
}

static void draw_track(const struct Focal_DialProps *props,
                       const struct Focal_DialStyle *style,
                       float width, float height)
{
    Clay_Color stops[TRACK_STOPS];
    if (!props->source || !props->source->track || !style->track_height) return;
    unsigned int count = props->source->track(props->context, props->item, stops,
                                              TRACK_STOPS);
    if (!count) return;
    if (count > TRACK_STOPS) count = TRACK_STOPS;
    if (count == 1u) stops[count++] = stops[0];
    /* The well's clip is square, so the strip's ends follow its rounded
     * bottom corners themselves: within a corner each pixel row starts where
     * the curve crosses it. Pieces break where the colors do. */
    const struct Focal_Theme *theme = Focal_theme();
    const struct Focal_Material card = Focal_Material_surface(theme->material,
        props->focused ? FOCAL_SURFACE_FOCUS : FOCAL_SURFACE_TRACK);
    /* Inside the card's outline, which is drawn over the strip. */
    const float border = (float)card.edge.width.left;
    const float radius = Focal_Material_corners(theme->material,
                                                theme->row_card.radius).bottomLeft - border;
    const float corner = radius + border;
    const unsigned int spans = count - 1u;
    /* Row 0 is the straight middle at full height; rows 1.. are the corners'
     * one-pixel rows. */
    for (unsigned int row = 0; row <= style->track_height; ++row) {
        const float above = (float)style->tick_bottom + (row ? (float)(row - 1u) : 0.0f);
        const float inset = row ? border + corner_inset(radius, above + 0.5f - border) : corner;
        /* The middle runs between the corners; a corner row from the curve to
         * the middle, on each side. */
        const float ranges[3][2] = {
            {corner, width - corner},
            {inset, corner},
            {width - corner, width - inset},
        };
        for (unsigned int part = row ? 1u : 0u; part < (row ? 3u : 1u); ++part) {
            for (unsigned int i = 0; i < spans; ++i) {
                const float left = width * (float)i / (float)spans;
                const float right = width * (float)(i + 1u) / (float)spans;
                const float from = left > ranges[part][0] ? left : ranges[part][0];
                const float to = right < ranges[part][1] ? right : ranges[part][1];
                if (to <= from) continue;
                track_piece(row * 32u + part * TRACK_STOPS + i, stops, count, width,
                            from, to, above, row ? 1.0f : (float)style->track_height);
            }
        }
    }
    (void)height;
}

/* Steps of scale laid out past each side of the well, so the scale can
 * move up to a step either way before it is laid out again. */
#define SCALE_REACH 2

/* The ticks and labels, laid out around step `laid` as they show at rest
 * there, into the scale's layer: `margin` pixels wider than the well on
 * each side. Motion moves the layer; the ticks' fades at the well's ends and
 * the lit ticks near the mark are those of the step it was laid out
 * around. */
static void scale_contents(const struct dial_state *state,
                           const struct Focal_DialStyle *style,
                           float width, float height, float margin)
{
    const struct Focal_DialProps *props = &state->props;
    const float position = (float)state->laid;
    const int active = state->laid_active;
    const unsigned int spacing = (unsigned int)state->spacing;
    const unsigned int major = Focal_Dial_major(style, props);
    const float middle = width / 2.0f;
    const float base = height - style->tick_bottom;
    const int reach = (int)(middle / (float)spacing) + SCALE_REACH;
    const int first = state->laid - reach;
    const int last = state->laid + reach + 1;
    for (int i = first; i <= last; ++i) {
        if (i < 0 || i >= (int)props->count) continue;
        const float x = middle + ((float)i - position) * spacing;
        if (x < -margin || x > width + margin) continue;
        const float near = active ?
            (1.0f - magnitude((float)i - position) / 2.5f) : 0.0f;
        const float lit = near > 0.0f ? near : 0.0f;
        const int labeled = ((i - (int)props->zero) % (int)major) == 0;
        const unsigned int tick_height = labeled ? style->major_tick_height :
            style->minor_tick_height;
        Clay_Color tick = Focal_theme()->text;
        tick = alpha(tick, (labeled ? 0.75f : 0.45f) + lit * 0.25f);
        tick = alpha(tick, edge_alpha(x, width, style->edge_fade));
        CLAY(FOCAL_IDI("tick", (uint32_t)i), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(style->tick_width),
                                  CLAY_SIZING_FIXED(tick_height)}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                .offset = {.x = margin + x - (float)style->tick_width / 2.0f,
                           .y = base - (float)tick_height}},
            .backgroundColor = tick,
            /* A rounded box draws as seven quads: only the few labeled ticks
             * are rounded, so a column of dials fits the frame's quads. */
            .cornerRadius = CLAY_CORNER_RADIUS(labeled ? (float)style->tick_width / 2.0f : 0.0f),
        }) {}
        if (labeled) {
            Clay_Color label = alpha(Focal_theme()->text,
                (0.55f + lit * 0.45f) * edge_alpha(x, width, style->edge_fade));
            const float label_bottom = style->label_top + style->label_size;
            dial_label(props, (unsigned int)i, style, margin + x, label_bottom, label,
                       style->label_size, 0);
        }
        for (unsigned int sub = 1; sub <= style->sub_tick_count; ++sub) {
            const float sub_x = x + (float)sub * (float)spacing /
                (float)(style->sub_tick_count + 1u);
            if (sub_x < -margin || sub_x > width + margin) continue;
            CLAY(FOCAL_IDI("minor tick", (uint32_t)i * 4u + sub), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(style->sub_tick_width),
                                      CLAY_SIZING_FIXED(style->sub_tick_height)}},
                .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                    .offset = {.x = margin + sub_x - (float)style->sub_tick_width / 2.0f,
                               .y = base - (float)style->sub_tick_height}},
                .backgroundColor = alpha(Focal_theme()->text,
                    0.28f * edge_alpha(sub_x, width, style->edge_fade)),
            }) {}
        }
    }
}

static void well_contents(const struct dial_state *state,
                          const struct Focal_DialStyle *style,
                          float width, float height)
{
    const struct Focal_DialProps *props = &state->props;
    const int active = state->laid_active;
    if (!props->count) return;
    const float margin = (float)SCALE_REACH * state->spacing + (float)style->label_width;
    /* The well's window onto the scale, and the scale moving in it. */
    FOCAL_LAYER(((Clay_ElementId){.id = state->window_id}),
        .layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIXED(height)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT},
        .clip = {.horizontal = true, .vertical = true}) {
        FOCAL_LAYER(((Clay_ElementId){.id = state->scale_id}),
            .layout = {.sizing = {CLAY_SIZING_FIXED(width + 2.0f * margin),
                                  CLAY_SIZING_FIXED(height)}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {.x = -margin}}) {
            scale_contents(state, style, width, height, margin);
        }
    }
    draw_track(props, style, width, height);
    const struct Focal_Material mark = Focal_Material_surface(
        Focal_theme()->material, FOCAL_SURFACE_MARK);
    const unsigned int mark_height = active ? style->active_mark_height :
        style->mark_height;
    /* The mark carries a thin dark rim so it reads over any picture. */
    CLAY(FOCAL_ID("center mark rim"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(style->mark_width + 2u),
                              CLAY_SIZING_FIXED(mark_height + 2u)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
            .attachPoints = {.element = CLAY_ATTACH_POINT_CENTER_BOTTOM,
                             .parent = CLAY_ATTACH_POINT_CENTER_BOTTOM},
            .offset = {.y = -(float)style->mark_bottom + 1.0f}},
        .backgroundColor = {0, 0, 0, 140},
        .cornerRadius = CLAY_CORNER_RADIUS((float)style->mark_width / 2.0f + 1.0f),
    }) {}
    CLAY(FOCAL_ID("center mark"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(style->mark_width),
                              CLAY_SIZING_FIXED(mark_height)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
            .attachPoints = {.element = CLAY_ATTACH_POINT_CENTER_BOTTOM,
                             .parent = CLAY_ATTACH_POINT_CENTER_BOTTOM},
            .offset = {.y = -(float)style->mark_bottom}},
        .backgroundColor = mark.fill,
        .cornerRadius = CLAY_CORNER_RADIUS((float)style->mark_width / 2.0f),
    }) {}
}

/* A named dial's value, at its title line's right end. */
static void value_text(const void *context)
{
    const struct dial_state *state = context;
    const struct Focal_DialStyle *style = &Focal_theme()->dial;
    struct Focal_ResolvedArtwork current;
    read_label(&state->props, state->props.current, &current);
    const unsigned int height = state->laid_active ?
        (style->value_size * 6u + 2u) / 5u : style->value_size;
    artwork(&current, height, Focal_theme()->text, 1);
}

static void draw(struct dial_state *state)
{
    const struct Focal_DialProps *props = &state->props;
    const struct Focal_DialStyle *style = &Focal_theme()->dial;
    const int named = props->name && props->name[0];
    /* This pass lays the scale out around `center`; the layer kept from the
     * last pass moves to show the position from there. */
    state->laid = state->center;
    state->laid_active = (uint8_t)dial_active(state);
    state->window_id = FOCAL_ID("scale window").id;
    state->scale_id = FOCAL_ID("scale").id;
    const uint16_t scale = Focal_Layer_index(state->scale_id);
    if (scale != FOCAL_LAYER_NONE) Focal_setLayerPosition(scale, scale_offset(state), 0.0f);
    const uint16_t window = Focal_Layer_index(state->window_id);
    if (window != FOCAL_LAYER_NONE && dial_moving(state)) bind_scale(state, window);
    const struct Focal_RowCardProps card = {
        .width = props->width, .height = props->height, .name = props->name,
        .trailing = named ? value_text : 0, .trailing_context = state,
        .focused = props->focused || state->laid_active, .changed = props->changed,
        .at_start = props->current == 0,
        .at_end = props->current + 1u >= props->count,
    };
    const Clay_ElementId layer = FOCAL_ID("dial");
    FOCAL_LAYER(layer,
        .layout = {.sizing = {CLAY_SIZING_FIXED(props->width),
                              CLAY_SIZING_FIXED(props->height)}},
        .interactive = true) {
        float well_height;
        FOCAL_ROW_CARD(&card, well_height)
            well_contents(state, style, props->width, well_height);
        Focal_own(state->window_id, 0, move, place, state);
        if (!props->inert) {
            (void)Focal_Gesture_attach(layer.id, FOCAL_GESTURE_TAP, 0, tapped, state);
            (void)Focal_Gesture_attach(layer.id, FOCAL_GESTURE_PAN, 0, panned, state);
        }
    }
}

void Focal_Dial(struct Focal_DialProps props)
{
    if (!props.count || !props.source || !props.source->label ||
        props.width <= 0.0f || props.height <= 0.0f) return;
    if (props.current >= props.count) props.current = props.count - 1u;
    FOCAL_COMPONENT(Dial) {
        struct dial_state *state = FOCAL_STATE(struct dial_state);
        if (!state) return;
        const float spacing = (float)Focal_Dial_spacing(&Focal_theme()->dial, &props);
        /* A value set from elsewhere (keys, undo, a reset) slides the scale
         * from where it shows to the new step; the model's answer to this
         * dial's own step does not move it. */
        if (props.current != state->model) {
            const int external = state->shown && !state->answering;
            if (external) {
                const int moving = dial_moving(state);
                if (!moving) Focal__DialMotion_rest(&state->motion, state->model, props.count);
                Focal__DialMotion_glide(&state->motion, props.current, Focal_nowMs(), moving);
                state->committed = props.current;
            }
            state->model = props.current;
        }
        state->motion.count = (uint16_t)props.count;
        state->shown = 1;
        state->answering = 0;
        state->props = props;
        state->spacing = spacing;
        recenter(state);
        draw(state);
    }
}
