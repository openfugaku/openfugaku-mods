/* A variable-width choice dial: cells travel under a fixed translucent plate. */
#include "ChoiceStrip.h"
#include "components_internal.h"
#include "dial_motion.h"
#include "focal_gesture.h"
#include "fm_focal_host.h"
#include "focal_ui.h"

#include <string.h>

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize ("O2")
#endif

/* The cells are laid out around one choice, `center`, into a layer wider
 * than the well; motion moves that layer and stretches the plate's, and the
 * cells are laid out again only when the choice they are laid out around or
 * the held choice changes (strip_needs_layout). */
struct choice_strip_state {
    struct Focal_ChoiceStripProps props;
    struct Focal_ChoiceStripStyle style;
    float widths[FOCAL_CHOICE_STRIP_MAX_CHOICES];
    float centers[FOCAL_CHOICE_STRIP_MAX_CHOICES];
    struct Focal__DialMotion motion;
    float well_top, well_height;
    /* The widest step between neighboring choices' centers. */
    float reach;
    uint32_t window_id, cells_id, plate_id;
    /* center: the choice the next pass lays the cells out around; laid and
     * laid_step: the choice and the held choice as the last pass laid out. */
    int16_t center, laid;
    uint16_t laid_step;
    uint32_t model_current;
    uint32_t geometry_revision;
    const struct Focal_ChoiceStripSource *geometry_source;
    const void *geometry_context;
    uint32_t geometry_item;
    uint8_t geometry_count, geometry_uppercase;
    uint16_t geometry_title_size, geometry_cell_gap, geometry_word_padding;
    uint16_t geometry_artwork_padding, geometry_artwork_width;
    uint16_t count, chosen;
    uint8_t initialized;
};

static unsigned int clamp_choice(int value, unsigned int count)
{
    if (!count) return 0;
    if (value < 0) return 0;
    if (value >= (int)count) return count - 1u;
    return (unsigned int)value;
}

static Clay_Color with_alpha(Clay_Color color, float alpha)
{
    if (alpha < 0.0f) alpha = 0.0f;
    if (alpha > 1.0f) alpha = 1.0f;
    color.a = (uint8_t)((float)color.a * alpha + 0.5f);
    return color;
}

static Clay_TextElementConfig caption_config(Clay_Color color)
{
    return (Clay_TextElementConfig){.fontSize = Focal_theme()->title_text_size,
        .textColor = color, .wrapMode = CLAY_TEXT_WRAP_NONE};
}

static float caption_width(const struct Focal_ResolvedArtwork *choice,
                           const struct Focal_ChoiceStripStyle *style)
{
    if (!choice->text.utf8[0]) return 2.0f * style->word_padding;
    struct Focal_ResolvedArtwork upper = *choice;
    Focal_Material_textCase(Focal_theme()->material, upper.text.utf8);
    const Clay_String text = Focal_modelString(&upper.text);
    Clay_TextElementConfig config = caption_config(style->other_ink);
    const float measured = Focal_measureText((Clay_StringSlice){.length = text.length,
        .chars = text.chars, .baseChars = text.chars}, &config).width;
    return measured + 2.0f * style->word_padding;
}

static void read_choice(const struct Focal_ChoiceStripProps *props, unsigned int index,
                        struct Focal_ResolvedArtwork *out)
{
    memset(out, 0, sizeof *out);
    if (props->source && props->source->choice)
        props->source->choice(props->context, props->item, index, out);
}

static float center_at(const struct choice_strip_state *state, float position)
{
    if (!state->count) return 0.0f;
    if (position <= 0.0f) {
        if (state->count < 2) return state->centers[0] + position * state->widths[0];
        return state->centers[0] + position * (state->centers[1] - state->centers[0]);
    }
    const float last = (float)state->count - 1.0f;
    if (position >= last) {
        if (state->count < 2) return state->centers[0] + (position - last) * state->widths[0];
        return state->centers[state->count - 1] + (position - last) *
            (state->centers[state->count - 1] - state->centers[state->count - 2]);
    }
    const unsigned int low = (unsigned int)position;
    const float amount = position - (float)low;
    return state->centers[low] + amount * (state->centers[low + 1] - state->centers[low]);
}

static float average_spacing(const struct choice_strip_state *state)
{
    if (state->count < 2) return state->widths[0] > 0.0f ? state->widths[0] : 1.0f;
    return (state->centers[state->count - 1] - state->centers[0]) /
        (float)(state->count - 1);
}

static float magnitude(float value)
{
    return value < 0.0f ? -value : value;
}

/* Tells the delegate when the held choice changes. */
static void choose(struct choice_strip_state *state, unsigned int value)
{
    value = clamp_choice((int)value, state->count);
    if (value == state->chosen) return;
    state->chosen = (uint16_t)value;
    if (state->props.delegate && state->props.delegate->chosen)
        state->props.delegate->chosen(state->props.context, state->props.item, value);
}

static int rounded_choice(float position)
{
    return (int)(position + (position < 0.0f ? -0.5f : 0.5f));
}

/* The plate's width at `position`: between the widths of the choices on
 * either side of it. */
static float plate_width_at(const struct choice_strip_state *state, float position)
{
    const unsigned int low = clamp_choice((int)position, state->count);
    const unsigned int high = low + 1u < state->count ? low + 1u : low;
    float fraction = position - (float)low;
    if (position < 0.0f) fraction = 0.0f;
    if (position > (float)state->count - 1.0f) fraction = 0.0f;
    return state->widths[low] + (state->widths[high] - state->widths[low]) * fraction;
}

static void recenter(struct choice_strip_state *state)
{
    const float position = state->motion.position;
    const float away = position - (float)state->center;
    if (state->motion.phase == FOCAL_DIAL_IDLE) state->center = (int16_t)rounded_choice(position);
    else if (away > 0.7f || away < -0.7f) state->center = (int16_t)rounded_choice(position);
}

/* Moves the cells' layer and stretches the plate's to show the strip's
 * position from where the last pass laid them out. */
static void place_layers(struct choice_strip_state *state)
{
    const uint16_t cells = Focal_Layer_index(state->cells_id);
    if (cells != FOCAL_LAYER_NONE)
        Focal_setLayerPosition(cells, center_at(state, (float)state->laid) -
                               center_at(state, state->motion.position), 0.0f);
    const uint16_t plate = Focal_Layer_index(state->plate_id);
    const float laid_width = plate_width_at(state, (float)state->laid);
    /* About the middle of the plate this pass lays out, which a pass that
     * changes its width has not given the layer yet. */
    if (plate != FOCAL_LAYER_NONE && laid_width > 0.0f)
        Focal_Layer_setScale(Focal_layerTree(), plate,
                             plate_width_at(state, state->motion.position) / laid_width,
                             1.0f, laid_width / 2.0f, 0.0f);
}

static int relayout_step(void *context)
{
    Focal_relayout(context);
    return 0;
}

/* 1 when the cells must be laid out again: the position has gone 0.7 of a
 * step past the choice they were laid out around (the held choice's reach,
 * dial_motion.h) or the held choice, drawn in the selected ink, changed. */
static int strip_needs_layout(struct choice_strip_state *state)
{
    recenter(state);
    return state->center != state->laid ||
           Focal__DialMotion_step(&state->motion) != state->laid_step;
}

/* The position's animation, on the strip's window. The cells' offset and
 * the plate's width follow the choices' uneven widths, so the owner moves
 * them each frame the position flies (FOCAL_FLIGHT_FOLLOWED). */
enum { POSITION_CHANNEL = 0 };

static int strip_moving(const struct choice_strip_state *state)
{
    return state->motion.phase == FOCAL_DIAL_COASTING ||
           state->motion.phase == FOCAL_DIAL_SETTLING;
}

/* Give the table the flight the motion asked for; a refused flight ends
 * where it would have rested. */
static void hand_over(struct choice_strip_state *state, uint16_t window)
{
    struct Focal_Flight flight;
    if (!Focal__DialMotion_takeFlight(&state->motion, &flight)) return;
    flight.flags |= FOCAL_FLIGHT_FOLLOWED;
    if (Focal_animate(window, POSITION_CHANNEL, &flight) != 0)
        Focal__DialMotion_refused(&state->motion);
}

/* Stop a flying position where the draw shows it: a finger takes it there. */
static void halt(struct choice_strip_state *state)
{
    const uint16_t window = Focal_Layer_index(state->window_id);
    float value = state->motion.position;
    if (window != FOCAL_LAYER_NONE && strip_moving(state))
        (void)Focal_animationStop(window, POSITION_CHANNEL, &value, 0);
    Focal__DialMotion_grab(&state->motion, value);
}

/* At rest on another choice than the one declared: the app kept its value,
 * or set one while a finger held the strip. */
static int strays(const struct choice_strip_state *state)
{
    return state->motion.phase == FOCAL_DIAL_IDLE &&
        Focal__DialMotion_step(&state->motion) !=
            clamp_choice((int)state->props.current, state->count);
}

/* Motion: once a frame while the position flies, when its flight ends, and
 * after input. Follow what the draw shows; a record at rest goes. */
static int move(void *context, uint16_t layer, double now_ms)
{
    struct choice_strip_state *state = context;
    struct Focal_AnimationValue value;
    (void)now_ms;
    if (state->motion.phase == FOCAL_DIAL_IDLE) return 0;
    const int recorded = Focal_animationValue(layer, POSITION_CHANNEL, &value);
    if (!Focal__DialMotion_shown(&state->motion, recorded ? &value : 0) && recorded &&
        value.phase == FOCAL_ANIMATION_REST)
        Focal_animationRemove(layer, POSITION_CHANNEL);
    hand_over(state, layer);
    if (!state->motion.gliding) choose(state, Focal__DialMotion_step(&state->motion));
    /* A motion callback never lays out: work on the next frame, which runs
     * before that frame's layout, asks for it. At rest on a choice other
     * than the declared value, the next declaration decides. */
    if (strip_needs_layout(state) || strays(state)) Focal_work(state, FM_FOCAL_CHANGE_FRAME, relayout_step);
    else place_layers(state);
    return 0;
}

/* After a pass declares the strip: a motion begun in it (a value set from
 * elsewhere) starts moving. */
static int place(void *context, uint16_t layer, double now_ms)
{
    struct choice_strip_state *state = context;
    (void)now_ms;
    if (state->motion.phase != FOCAL_DIAL_IDLE) Focal_startMotion(layer);
    return 0;
}

static void start_motion(struct choice_strip_state *state)
{
    const uint16_t window = Focal_Layer_index(state->window_id);
    if (window != FOCAL_LAYER_NONE) Focal_startMotion(window);
    if (strip_needs_layout(state)) Focal_relayout(state);
    else place_layers(state);
}

static float position_at_x(const struct choice_strip_state *state, float x)
{
    const float desired = center_at(state, state->motion.position) + x - state->props.width / 2.0f;
    if (state->count < 2) return 0.0f;
    if (desired <= state->centers[0])
        return (desired - state->centers[0]) /
            (state->centers[1] - state->centers[0]);
    for (unsigned int i = 0; i + 1 < state->count; ++i) {
        if (desired <= state->centers[i + 1])
            return i + (desired - state->centers[i]) /
                (state->centers[i + 1] - state->centers[i]);
    }
    return (float)state->count - 1.0f +
        (desired - state->centers[state->count - 1]) /
        (state->centers[state->count - 1] - state->centers[state->count - 2]);
}

static int in_well(const struct choice_strip_state *state, const struct Focal_Gesture *gesture)
{
    return gesture->local_y >= state->well_top &&
        gesture->local_y < state->well_top + state->well_height;
}

/* A tap chooses the cell under the finger, and the strip slides it under the
 * plate. */
static int tapped(void *context, const struct Focal_Gesture *gesture)
{
    struct choice_strip_state *state = context;
    if (gesture->phase != FOCAL_GESTURE_RECOGNIZED || !in_well(state, gesture)) return 1;
    const float position = position_at_x(state, gesture->local_x);
    unsigned int closest = clamp_choice((int)(position + 0.5f), state->count);
    if (position < 0.0f) closest = 0;
    Focal__DialMotion_glide(&state->motion, closest, gesture->time_ms, strip_moving(state));
    choose(state, closest);
    start_motion(state);
    return 1;
}

static int panned(void *context, const struct Focal_Gesture *gesture)
{
    struct choice_strip_state *state = context;
    switch (gesture->phase) {
    case FOCAL_GESTURE_SHOULD_RECEIVE:
        /* A finger down stops the strip where it shows. */
        if (!in_well(state, gesture)) return 0;
        halt(state);
        state->chosen = (uint16_t)Focal__DialMotion_step(&state->motion);
        return 1;
    case FOCAL_GESTURE_SHOULD_BEGIN:
        return magnitude(gesture->translation_x) > magnitude(gesture->translation_y);
    case FOCAL_GESTURE_BEGAN:
        halt(state);
        Focal__DialMotion_beginDrag(&state->motion);
        /* fall through */
    case FOCAL_GESTURE_CHANGED:
        Focal__DialMotion_drag(&state->motion, gesture->translation_x, average_spacing(state));
        break;
    case FOCAL_GESTURE_ENDED:
        Focal__DialMotion_drag(&state->motion, gesture->translation_x, average_spacing(state));
        Focal__DialMotion_release(&state->motion, gesture->velocity_x, average_spacing(state),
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

static void strip_artwork(struct choice_strip_state *state,
                          const struct Focal_ResolvedArtwork *choice,
                          unsigned int index, uint32_t key, Clay_Color ink)
{
    const struct Focal_ChoiceStripStyle *style = &state->style;
    CLAY(FOCAL_IDI("art viewport", key), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(style->artwork_width),
                              CLAY_SIZING_FIXED(style->artwork_height)},
                   .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
        .clip = {.horizontal = true, .vertical = true},
    }) {
        if (choice->ink_right > choice->ink_left && choice->ink_bottom > choice->ink_top &&
            choice->width && choice->height) {
            const float sx = (float)style->artwork_width /
                (float)(choice->ink_right - choice->ink_left);
            const float sy = (float)style->artwork_height /
                (float)(choice->ink_bottom - choice->ink_top);
            const float scale = sx < sy ? sx : sy;
            const float height = (float)choice->height * scale;
            const float x = (float)style->artwork_width / 2.0f -
                ((float)choice->ink_left + (float)choice->ink_right) * scale / 2.0f;
            const float y = (float)style->artwork_height / 2.0f -
                ((float)choice->ink_top + (float)choice->ink_bottom) * scale / 2.0f;
            CLAY(FOCAL_IDI("ink-fit", key), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(choice->width * scale),
                                      CLAY_SIZING_FIXED(height)}},
                .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                    .attachPoints = {.element = CLAY_ATTACH_POINT_LEFT_TOP,
                                     .parent = CLAY_ATTACH_POINT_LEFT_TOP},
                    .offset = {.x = x, .y = y}},
            }) { Focal_Artwork((struct Focal_ArtworkProps){.artwork = choice,
                .index = index, .height = (unsigned int)(height + 0.5f), .color = ink}); }
        } else {
            unsigned int height = choice->height < style->artwork_height ?
                choice->height : style->artwork_height;
            if (choice->width && choice->height &&
                choice->width * height > style->artwork_width * choice->height)
                height = style->artwork_width * choice->height / choice->width;
            Focal_Artwork((struct Focal_ArtworkProps){.artwork = choice, .index = index,
                .height = height, .color = ink});
        }
    }
}

static void choice_cell(struct choice_strip_state *state, unsigned int index,
                        uint32_t key, struct Focal_ResolvedArtwork *choice,
                        float left, float alpha)
{
    const struct Focal_ChoiceStripStyle *style = &state->style;
    const Clay_Color ink = with_alpha(index == Focal__DialMotion_step(&state->motion) ? style->selected_ink :
                                      style->other_ink, alpha);
    CLAY(FOCAL_IDI("cell", key), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(state->widths[index]),
                              CLAY_SIZING_GROW(0)},
                   .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                      .y = CLAY_ALIGN_Y_CENTER}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
            .attachPoints = {.element = CLAY_ATTACH_POINT_LEFT_TOP,
                             .parent = CLAY_ATTACH_POINT_LEFT_TOP},
            .offset = {.x = left}, .clipTo = CLAY_CLIP_TO_ATTACHED_PARENT},
    }) {
        if (choice->kind == FOCAL_ARTWORK_CAPTION) {
            Focal_Material_textCase(Focal_theme()->material, choice->text.utf8);
            Focal_Artwork((struct Focal_ArtworkProps){.artwork = choice,
                .index = index, .height = Focal_theme()->title_text_size, .color = ink});
        } else strip_artwork(state, choice, index, key, ink);
    }
}

static float edge_alpha(float x, float width, float fade)
{
    const float edge = x < width - x ? x : width - x;
    if (edge <= 0.0f) return 0.0f;
    return edge < fade ? edge / fade : 1.0f;
}

/* GL has no alpha mask: a cell reaching into the well's fading ends takes
 * the mean of the prototype's gradient over its visible part. */
static float span_alpha(float from, float to, float width, float fade)
{
    enum { SAMPLES = 8 };
    if (to <= from || fade <= 0.0f) return 1.0f;
    float sum = 0.0f;
    for (unsigned int i = 0; i < SAMPLES; ++i)
        sum += edge_alpha(from + (to - from) * ((float)i + 0.5f) / SAMPLES, width, fade);
    return sum / SAMPLES;
}

/* A cell's ink fade: the prototype's gradient over its part inside the
 * well. A cell outside the well, shown only once motion carries it in,
 * takes the fade of one just inside the nearer end. */
static float cell_alpha(float left, float right, float from, float to,
                        float width, float fade)
{
    if (right <= from) {
        right = from + (right - left);
        left = from;
    } else if (left >= to) {
        left = to - (right - left);
        right = to;
    }
    const float shown_left = left < from ? from : left;
    const float shown_right = right > to ? to : right;
    return span_alpha(shown_left, shown_right, width, fade);
}

static void draw(struct choice_strip_state *state)
{
    const struct Focal_ChoiceStripProps *props = &state->props;
    const struct Focal_ChoiceStripStyle *style = &state->style;
    const struct Focal_Material plate = Focal_Material_surface(Focal_theme()->material,
                                                               FOCAL_SURFACE_CHOSEN);
    /* This pass lays the cells out around `center`; the layers kept from the
     * last pass move to show the position from there. */
    state->laid = state->center;
    state->laid_step = (uint16_t)Focal__DialMotion_step(&state->motion);
    state->window_id = FOCAL_ID("choice content").id;
    state->cells_id = FOCAL_ID("choice cells").id;
    state->plate_id = FOCAL_ID("plate").id;
    place_layers(state);
    const float plate_width = plate_width_at(state, (float)state->laid);
    const float offset = center_at(state, (float)state->laid) - props->width / 2.0f;
    float fade_width = (float)style->edge_fade;
    if (fade_width > props->width / 2.0f) fade_width = props->width / 2.0f;
    /* As the prototype: the choices fill the well, fading over its outer
     * edge_fade pixels, with the card's chevrons over the fade. A changed
     * row's dot sits at the left edge, before the choices. */
    const int named = props->name && props->name[0];
    const float from = props->changed && !named ? 7.0f : 0.0f;
    const float to = props->width;
    const float margin = state->reach;
    const unsigned int current = clamp_choice((int)props->current, state->count);
    const struct Focal_RowCardProps card = {
        .width = props->width, .height = props->height, .name = props->name,
        .focused = props->focused, .changed = props->changed,
        .at_start = current == 0, .at_end = current + 1u >= state->count,
    };

    const Clay_ElementId layer = FOCAL_ID("choice strip");
    FOCAL_LAYER(layer,
        .layout = {.sizing = {CLAY_SIZING_FIXED(props->width),
                              CLAY_SIZING_FIXED(props->height)}},
        .interactive = true) {
    float well_height;
    FOCAL_ROW_CARD(&card, well_height) {
        state->well_height = well_height;
        state->well_top = props->height - well_height;
        FOCAL_LAYER(((Clay_ElementId){.id = state->plate_id}),
            .layout = {.sizing = {CLAY_SIZING_FIXED(plate_width),
                                  CLAY_SIZING_FIXED(well_height - 2.0f * style->plate_inset)}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                .attachPoints = {.element = CLAY_ATTACH_POINT_CENTER_CENTER,
                                 .parent = CLAY_ATTACH_POINT_CENTER_CENTER}},
            FOCAL_MATERIAL_FILL(plate),
            .cornerRadius = Focal_Material_corners(Focal_theme()->material,
                                                    style->plate_radius)) {}
        if (to > from) {
            /* The well's window onto the cells, and the cells moving in it. */
            FOCAL_LAYER(((Clay_ElementId){.id = state->window_id}),
                .layout = {.sizing = {CLAY_SIZING_FIXED(to - from),
                                      CLAY_SIZING_FIXED(well_height)}},
                .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                    .attachPoints = {.element = CLAY_ATTACH_POINT_LEFT_TOP,
                                     .parent = CLAY_ATTACH_POINT_LEFT_TOP},
                    .offset = {.x = from}},
                .clip = {.horizontal = true, .vertical = true}) {
                FOCAL_LAYER(((Clay_ElementId){.id = state->cells_id}),
                    .layout = {.sizing = {CLAY_SIZING_FIXED(to - from + 2.0f * margin),
                                          CLAY_SIZING_FIXED(well_height)}},
                    .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                        .offset = {.x = -margin}}) {
                    for (unsigned int i = 0; i < state->count; ++i) {
                        const float left = state->centers[i] - state->widths[i] / 2.0f - offset;
                        const float right = left + state->widths[i];
                        if (right <= from - margin || left >= to + margin) continue;
                        struct Focal_ResolvedArtwork choice;
                        read_choice(props, i, &choice);
                        choice_cell(state, i, i, &choice, margin + left - from,
                            cell_alpha(left, right, from, to, props->width, fade_width));
                    }
                }
            }
            Focal_own(state->window_id, 0, move, place, state);
        }
    }
    if (!props->inert) {
        (void)Focal_Gesture_attach(layer.id, FOCAL_GESTURE_TAP, 0, tapped, state);
        (void)Focal_Gesture_attach(layer.id, FOCAL_GESTURE_PAN, 0, panned, state);
    }
    }
}

void Focal_ChoiceStrip(struct Focal_ChoiceStripProps props)
{
    FOCAL_COMPONENT(ChoiceStrip) {
        struct choice_strip_state *state = FOCAL_STATE(struct choice_strip_state);
        if (!state || !props.source || props.count == 0 || props.width <= 0.0f ||
            props.height <= 0.0f) return;
        state->props = props;
        state->style = Focal_theme()->choice_strip;
        state->count = (uint16_t)(props.count < FOCAL_CHOICE_STRIP_MAX_CHOICES ?
            props.count : FOCAL_CHOICE_STRIP_MAX_CHOICES);
        if (!state->initialized) {
            const unsigned int current = clamp_choice((int)props.current, state->count);
            Focal__DialMotion_rest(&state->motion, current, state->count);
            state->chosen = (uint16_t)current;
            state->model_current = props.current;
            state->initialized = 1;
        } else if (props.current != state->model_current || strays(state)) {
            state->model_current = props.current;
            /* A value set from elsewhere (keys, the dial, undo), or kept by
             * the app when the strip asked for another, slides the strip
             * from where it shows to it. */
            if (state->motion.phase == FOCAL_DIAL_IDLE ||
                state->motion.phase == FOCAL_DIAL_SETTLING) {
                const unsigned int current = clamp_choice((int)props.current, state->count);
                Focal__DialMotion_glide(&state->motion, current, Focal_nowMs(),
                                        strip_moving(state));
                state->chosen = (uint16_t)current;
            }
        }
        state->motion.count = state->count;
        state->motion.settle_ms = state->style.settle_ms;
        const uint8_t uppercase = (uint8_t)(Focal_theme()->material.uppercase ||
            Focal_theme()->material.look == FOCAL_MATERIAL_FUJIMOD);
        const int geometry_changed = props.geometry_revision == 0 ||
            state->geometry_revision != props.geometry_revision ||
            state->geometry_source != props.source || state->geometry_context != props.context ||
            state->geometry_item != props.item || state->geometry_count != state->count ||
            state->geometry_uppercase != uppercase ||
            state->geometry_title_size != Focal_theme()->title_text_size ||
            state->geometry_cell_gap != state->style.cell_gap ||
            state->geometry_word_padding != state->style.word_padding ||
            state->geometry_artwork_padding != state->style.artwork_padding ||
            state->geometry_artwork_width != state->style.artwork_width;
        if (geometry_changed) {
            float x = (float)state->style.cell_gap;
            state->reach = 0.0f;
            for (unsigned int i = 0; i < state->count; ++i) {
                struct Focal_ResolvedArtwork choice;
                read_choice(&props, i, &choice);
                const float width = choice.kind == FOCAL_ARTWORK_CAPTION ?
                    caption_width(&choice, &state->style) :
                    (float)state->style.artwork_width + 2.0f * state->style.artwork_padding;
                state->widths[i] = width;
                state->centers[i] = x + width / 2.0f;
                x += width + state->style.cell_gap;
                const float step = i ? state->centers[i] - state->centers[i - 1] : width;
                if (step > state->reach) state->reach = step;
            }
            /* Widths of glyphs that have not arrived are estimates: the
             * layout that follows them measures again. */
            state->geometry_revision = Focal_measureEstimated() ? 0 : props.geometry_revision;
            state->geometry_source = props.source;
            state->geometry_context = props.context;
            state->geometry_item = props.item;
            state->geometry_count = (uint8_t)state->count;
            state->geometry_uppercase = uppercase;
            state->geometry_title_size = Focal_theme()->title_text_size;
            state->geometry_cell_gap = state->style.cell_gap;
            state->geometry_word_padding = state->style.word_padding;
            state->geometry_artwork_padding = state->style.artwork_padding;
            state->geometry_artwork_width = state->style.artwork_width;
        }
        recenter(state);
        draw(state);
    }
}
