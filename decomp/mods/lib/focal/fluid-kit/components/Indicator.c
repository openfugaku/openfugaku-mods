#include "focal_effects_filters.h"
#include "../fluid_kit_internal.h"
#include "TextLayout.h"
#include "focal_gesture.h"
#include "focal_focus.h"
#include "focal_content.h"
#include "../core/FluidMath.h"

/* Indicator: one thumb that flies onto whichever item is pointed at or
 * chosen, ported from Fluid Kit's `indicator/index.ts` (MIT, Copyright (c)
 * 2026 Mikhail Mogilnikov). The thumb's center, its size and how present it
 * is are five spring channels; the items themselves never move.
 *
 * Upstream measures its items in the page and hit-tests a pointer against
 * those boxes. Focal has the labels and the text metrics before the pass, so
 * the items' boxes are measured here: each is its label plus the item's
 * padding, in a row or column with the container's padding and gap. The thumb is drawn
 * over them from the springs' current values, and the motion phase asks for
 * another pass while they move. */

enum { IND_CX, IND_CY, IND_W, IND_H, IND_P, IND_CHANNELS };

#define INDICATOR_ITEMS 16u
#define INDICATOR_ITEM_PADDING 14u
#define INDICATOR_GAP 2u
#define INDICATOR_SEPARATOR 7u

enum { INDICATOR_MISS = -1, INDICATOR_BETWEEN = -2 };

/* The live indicators, so `Focal_FluidIndicator_state` can answer for a
 * placed one. A state leaves the list when its record is reclaimed. */
static struct {
    uint32_t id;
    struct Focal_FluidIndicatorState *state;
} indicator_live[8];
static unsigned int indicator_count;

struct Focal_FluidIndicatorSprings Focal_FluidIndicatorSprings_defaults(void)
{
    /* Quick and without overshoot, most of the way from one item to the next
     * in three or four frames, as iOS menus are (upstream's durations). */
    struct Focal_FluidIndicatorSprings springs = {
        {0.10f, 0.0f, 0.0f}, {0.10f, 0.0f, 0.0f},
        {0.11f, 0.0f, 0.0f}, {0.11f, 0.0f, 0.0f},
        {0.12f, 0.0f, 0.0f},
    };
    return springs;
}

static struct Focal_FluidSpringSet indicator_springSet(void)
{
    struct Focal_FluidIndicatorSprings springs = Focal_FluidIndicatorSprings_defaults();
    struct Focal_FluidSpringSet set = {0};
    set.per_channel = 1;
    set.channel[IND_CX] = springs.x;
    set.channel[IND_CY] = springs.y;
    set.channel[IND_W] = springs.width;
    set.channel[IND_H] = springs.height;
    set.channel[IND_P] = springs.presence;
    return set;
}

static void indicator_target(const struct Focal_FluidIndicatorFrame *frame,
                             float target[IND_CHANNELS])
{
    target[IND_CX] = frame->x + frame->width * 0.5f;
    target[IND_CY] = frame->y + frame->height * 0.5f;
    target[IND_W] = frame->width;
    target[IND_H] = frame->height;
    target[IND_P] = 1.0f;
}

void Focal_FluidIndicator_to(struct Focal_FluidIndicatorState *state,
                             unsigned int index, int instant)
{
    float target[IND_CHANNELS];
    if (!state) return;
    Focal_FluidMotion_values(&state->motion, target, IND_CHANNELS);
    if (state->active < state->count)
        indicator_target(&state->frames[state->active], target);
    target[IND_P] = 0.0f;
    if (index < state->count && index < INDICATOR_ITEMS &&
        state->frames[index].width > 0.0f && !state->props.items[index].disabled) {
        indicator_target(&state->frames[index], target);
        instant |= state->motion.channels[IND_P].position < 0.01f;
    } else {
        index = FOCAL_FLUID_INDICATOR_REST;
    }
    state->active = index;
    instant |= Focal_accessibility() & FOCAL_REDUCED_MOTION;
    if (instant) Focal_FluidMotion_rest(&state->motion, target, 0);
    else Focal_FluidMotion_to(&state->motion, target, 0, Focal_nowMs());
}

/* A resting thumb moves with its cell's layout. A thumb already flying
 * between cells follows the changing destination on its existing spring. */
static void indicator_followFrame(struct Focal_FluidIndicatorState *state)
{
    if (state->active >= state->count) return;
    if (!state->motion.moving) {
        Focal_FluidIndicator_to(state, state->active, 1);
        return;
    }
    float target[IND_CHANNELS];
    indicator_target(&state->frames[state->active], target);
    Focal_FluidMotion_retarget(&state->motion, target, Focal_nowMs());
}

struct Focal_FluidIndicatorState *Focal_FluidIndicator_state(uint32_t id)
{
    unsigned int i;
    for (i = 0; i < indicator_count; ++i)
        if (indicator_live[i].id == id) return indicator_live[i].state;
    return 0;
}

static void indicator_forget(void *context)
{
    struct Focal_FluidIndicatorState *state = context;
    unsigned int i;
    for (i = 0; i < indicator_count; ++i) {
        if (indicator_live[i].state != state) continue;
        indicator_live[i] = indicator_live[--indicator_count];
        return;
    }
}

static void indicator_remember(uint32_t id, struct Focal_FluidIndicatorState *state)
{
    unsigned int i;
    for (i = 0; i < indicator_count; ++i) {
        if (indicator_live[i].id == id) {
            indicator_live[i].state = state;
            return;
        }
    }
    if (indicator_count < sizeof indicator_live / sizeof indicator_live[0]) {
        indicator_live[indicator_count].id = id;
        indicator_live[indicator_count].state = state;
        ++indicator_count;
    }
}

/* Hit testing uses the attached track's local coordinates, including when
 * an enclosing layer is scaled. Gaps between cells hold the last target. */
static int indicator_itemAt(const struct Focal_FluidIndicatorState *state,
                           const struct Focal_Gesture *gesture)
{
    const float x = gesture->local_x, y = gesture->local_y;
    const int vertical = state->props.vertical;
    for (unsigned int i = 0; i < state->count; ++i) {
        const struct Focal_FluidIndicatorFrame *frame = &state->frames[i];
        const int within_x = x >= frame->x && x < frame->x + frame->width;
        const int within_y = y >= frame->y && y < frame->y + frame->height;
        if (within_x && within_y) return (int)i;
        if (i == 0) continue;
        const struct Focal_FluidIndicatorFrame *previous = &state->frames[i - 1];
        if (vertical ? within_x && y >= previous->y + previous->height && y < frame->y
                     : within_y && x >= previous->x + previous->width && x < frame->x)
            return INDICATOR_BETWEEN;
    }
    return INDICATOR_MISS;
}

static int indicator_usable(const struct Focal_FluidIndicatorState *state, int index)
{
    return index >= 0 && (unsigned int)index < state->count &&
        !state->props.items[index].disabled;
}

/* Keep moving on the same spring until the pointer actually changes target. */
static void indicator_point(struct Focal_FluidIndicatorState *state, int found, int report)
{
    if (found == INDICATOR_BETWEEN) return;
    const int item = indicator_usable(state, found) ? found : INDICATOR_MISS;
    if ((unsigned int)item == state->active) return;
    Focal_FluidIndicator_to(state, (unsigned int)item, 0);
    if (report && state->props.on_active)
        state->props.on_active(state->props.context, item);
}

static int indicator_rest(const struct Focal_FluidIndicatorState *state)
{
    if (state->props.controlled && state->props.active < state->count)
        return (int)state->props.active;
    if (state->pointer_over) return state->hovered;
    if (!state->props.no_focus && state->focus_shown >= 0) return state->focus_shown;
    return state->selected < state->count ? (int)state->selected : INDICATOR_MISS;
}

static int indicator_memberItem(const struct Focal_FluidIndicatorState *state,
                                uint32_t member)
{
    for (unsigned int i = 0; i < state->count; ++i)
        if (member && state->cell_id[i] == member) return (int)i;
    return INDICATOR_MISS;
}

static void indicator_focused(void *context, uint32_t member)
{
    struct Focal_FluidIndicatorState *state = context;
    state->focus_shown = indicator_memberItem(state, member);
    if (!state->props.no_focus) Focal_relayout(state);
}

static void indicator_choose(struct Focal_FluidIndicatorState *state, unsigned int index)
{
    if (!state->props.controlled) state->selected = index;
    if (state->group_ready && !state->props.no_focus && Focal_focusedLayer() == state->group_id) {
        state->focus_shown = (int)index;
        Focal_focus(state->group_id, state->cell_id[index]);
    }
    if (state->props.on_select) state->props.on_select(state->props.context, index);
    indicator_point(state, indicator_rest(state), 1);
    Focal_relayout(state);
}

static void indicator_selectMember(void *context, uint32_t member)
{
    struct Focal_FluidIndicatorState *state = context;
    const int item = indicator_memberItem(state, member);
    if (indicator_usable(state, item)) indicator_choose(state, (unsigned int)item);
}

static void indicator_finishPress(struct Focal_FluidIndicatorState *state)
{
    state->pressing = 0;
    indicator_point(state, indicator_rest(state), 1);
    Focal_relayout(state);
}

static int indicator_tap(void *context, const struct Focal_Gesture *gesture)
{
    struct Focal_FluidIndicatorState *state = context;
    const int found = indicator_itemAt(state, gesture);
    switch (gesture->phase) {
    case FOCAL_GESTURE_SHOULD_RECEIVE: return 1;
    case FOCAL_GESTURE_PRESSED:
        state->pressing = 1;
        indicator_point(state, found, 1);
        Focal_relayout(state);
        return 1;
    case FOCAL_GESTURE_RECOGNIZED:
        state->pressing = 0;
        if (indicator_usable(state, found)) {
            indicator_choose(state, (unsigned int)found);
            return 1;
        }
        indicator_finishPress(state);
        return 0;
    case FOCAL_GESTURE_UNPRESSED:
    case FOCAL_GESTURE_CANCELED:
        indicator_finishPress(state);
        return 1;
    default: return 0;
    }
}

static int indicator_pan(void *context, const struct Focal_Gesture *gesture)
{
    struct Focal_FluidIndicatorState *state = context;
    const int found = indicator_itemAt(state, gesture);
    switch (gesture->phase) {
    case FOCAL_GESTURE_SHOULD_RECEIVE:
        state->down = (unsigned int)found;
        return 1;
    case FOCAL_GESTURE_SHOULD_BEGIN: {
        const float horizontal = fluid_abs(gesture->translation_x);
        const float vertical = fluid_abs(gesture->translation_y);
        return state->props.vertical ? vertical >= horizontal : horizontal >= vertical;
    }
    case FOCAL_GESTURE_BEGAN:
        state->pressing = 1;
        /* Fall through to follow the point that began the pan. */
        /* fall through */
    case FOCAL_GESTURE_CHANGED:
        indicator_point(state, found, 1);
        Focal_relayout(state);
        return 1;
    case FOCAL_GESTURE_ENDED:
        state->pressing = 0;
        if (!state->props.no_click && indicator_usable(state, found) &&
            (unsigned int)found != state->down)
            indicator_choose(state, (unsigned int)found);
        else indicator_finishPress(state);
        return 1;
    case FOCAL_GESTURE_CANCELED:
        indicator_finishPress(state);
        return 1;
    default: return 0;
    }
}

static int indicator_hover(void *context, const struct Focal_Gesture *gesture)
{
    struct Focal_FluidIndicatorState *state = context;
    if (gesture->phase == FOCAL_GESTURE_ENDED) {
        state->pointer_over = 0;
    } else {
        const int found = indicator_itemAt(state, gesture);
        if (found == INDICATOR_BETWEEN) return 1;
        state->pointer_over = 1;
        state->hovered = found;
    }
    if (!state->pressing) {
        const unsigned int previous = state->active;
        indicator_point(state, indicator_rest(state), 1);
        if (previous != state->active) Focal_relayout(state);
    }
    return 1;
}

/* A thumb's frame and its rounded rectangle both resize. Its own content
 * pass can repaint that rectangle without laying out the cells again. */
static void indicator_thumb(const void *context)
{
    const struct Focal_FluidIndicatorState *state = context;
    const unsigned int height = state->props.height ? state->props.height : 44;
    const unsigned int radius = state->props.item_radius ? state->props.item_radius : height / 2;
    const Clay_Color thumb = state->pressing && state->props.pressed_thumb.a ? state->props.pressed_thumb :
        state->props.thumb.a ? state->props.thumb : (Clay_Color){255, 255, 255, 255};
    CLAY(Focal_id(state->thumb_id, CLAY_STRING("thumb fill")), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
        .backgroundColor = thumb,
        .cornerRadius = CLAY_CORNER_RADIUS(radius),
    }) {}
}

static float indicator_inset(const struct Focal_FluidIndicatorState *state)
{
    return state->group_ready ? (state->props.item_padding ? state->props.item_padding : 3) : 0;
}

static void indicator_placeThumb(const struct Focal_FluidIndicatorState *state)
{
    const uint16_t thumb = Focal_Layer_index(state->thumb_id);
    if (thumb == FOCAL_LAYER_NONE) return;
    const float inset = indicator_inset(state);
    float values[IND_CHANNELS];
    Focal_FluidMotion_values(&state->motion, values, IND_CHANNELS);
    Focal_setLayerFrame(thumb, values[IND_CX] - values[IND_W] * 0.5f - inset,
        values[IND_CY] - values[IND_H] * 0.5f - inset,
        values[IND_W] > 1 ? values[IND_W] : 1, values[IND_H] > 1 ? values[IND_H] : 1);
    const float vx = state->motion.channels[IND_CX].velocity;
    const float vy = state->motion.channels[IND_CY].velocity;
    const float speed = fluid_sqrt(vx * vx + vy * vy);
    const float fade = fluid_min(0.3f, speed * 0.00015f);
    const float blur = fluid_min(6, speed * 0.0025f);
    Focal_setLayerOpacity(thumb, values[IND_P] * (1 - fade));
    Focal_Effects_foregroundBlur(Focal_layerTree(), Focal_layerId(thumb), blur > 0.33f ? blur : 0);
    Focal_Content_refresh(state->thumb_id);
}

static int indicator_move(void *context, uint16_t layer, double now_ms)
{
    struct Focal_FluidIndicatorState *state = context;
    (void)layer;
    const int moving = Focal_FluidMotion_follow(&state->motion, now_ms);
    indicator_placeThumb(state);
    return moving;
}

/* Placement starts the owner's motion while the springs move. */
static int indicator_place(void *context, uint16_t layer, double now_ms)
{
    struct Focal_FluidIndicatorState *state = context;
    (void)now_ms;
    if (!state) return 0;
    indicator_placeThumb(state);
    /* On a screen with nothing focused the chosen cell takes it, as a
     * control does: the arrow keys then move between the group's items. */
    if (!state->focus_taken && state->group_ready && !Focal_focusedLayer() &&
        state->selected < state->count && state->cell_id[state->selected]) {
        state->focus_taken = 1;
        (void)Focal_focusEnter(state->group_id);
    }
    if (state->motion.moving) Focal_startMotion(layer);
    return 0;
}

/* How wide an item is: its label at the pass's text size, padded. */
static float indicator_itemWidth(const struct Focal_FluidIndicatorItem *item,
                                 unsigned short text_size)
{
    Clay_StringSlice text;
    Clay_TextElementConfig config = {.fontSize = text_size,
                                     .wrapMode = CLAY_TEXT_WRAP_NONE};
    float width = 0.0f;
    const char *label = item->label ? item->label : item->value;
    if (!label) return (float)(INDICATOR_ITEM_PADDING * 2u);
    text = (Clay_StringSlice){.chars = label, .baseChars = label,
                              .length = (int32_t)Focal_Fluid_text(label).length};
    width = Focal_measureText(text, &config).width;
    return width + (float)(INDICATOR_ITEM_PADDING * 2u);
}

void Focal_FluidIndicator(struct Focal_FluidIndicatorProps props)
{
    FOCAL_COMPONENT(FluidIndicator) {
        struct Focal_FluidIndicatorState *state = FOCAL_STATE(struct Focal_FluidIndicatorState);
        const Clay_ElementId root_id = FOCAL_ID("indicator");
        const unsigned short height = props.height ? props.height : 44;
        const unsigned short radius = props.radius ? props.radius : props.vertical ? 24 : height / 2;
        const unsigned short text_size = props.text_size ? props.text_size : 15;
        const unsigned short padding = props.item_padding ? props.item_padding : 3;
        const unsigned short gap = props.contiguous_items ? 0 : INDICATOR_GAP;
        const Clay_Color track = props.track.a ? props.track :
            (Clay_Color){32, 34, 40, 255};
        const Clay_Color text = props.text.a ? props.text :
            (Clay_Color){140, 146, 158, 255};
        const Clay_Color selected_text = props.selected_text.a ? props.selected_text :
            (Clay_Color){24, 26, 30, 255};
        struct Focal_FluidTextLayout labels[INDICATOR_ITEMS];
        unsigned int i;
        if (!state) return;
        state->props = props;
        state->root_id = root_id.id;
        /* The thumb's frame, fade and blur are placed from the springs'
         * values and speed, so the owner follows them. */
        Focal_FluidMotion_attach(&state->motion, root_id.id, 0, 1);
        state->count = props.items ? (props.count < INDICATOR_ITEMS ? props.count : INDICATOR_ITEMS) : 0;
        /* Menu rows share a width, measured from the labels or the track. */
        float widest = 0;
        for (i = 0; i < state->count; ++i) {
            state->cell_id[i] = FOCAL_IDI("cell", i).id;
            const struct Focal_FluidIndicatorItem *item = &props.items[i];
            if (props.animate_labels && !props.draw_item) {
                labels[i] = Focal_FluidText_prepare(FOCAL_IDI("animated label", i),
                    (struct Focal_FluidTextProps){.text = item->label ? item->label : item->value,
                        .size = text_size, .roll_digits = 1});
                state->frames[i].width = labels[i].width + INDICATOR_ITEM_PADDING * 2;
            } else state->frames[i].width = indicator_itemWidth(item, text_size);
            if (item->width && !props.vertical) state->frames[i].width = item->width;
            widest = fluid_max(widest, state->frames[i].width);
        }
        if (props.width) widest = fluid_max(1, props.width - padding * 2.0f);
        float along = padding;
        for (i = 0; i < state->count; ++i) {
            struct Focal_FluidIndicatorFrame *frame = &state->frames[i];
            if (props.vertical) {
                if (i && props.items[i].separator_before) along += INDICATOR_SEPARATOR + gap;
                *frame = (struct Focal_FluidIndicatorFrame){padding, along, widest, height};
                along += height + gap;
            } else {
                frame->x = along;
                frame->y = padding;
                frame->height = fluid_max(1, height - padding * 2.0f);
                along += frame->width + gap;
            }
        }
        /* The explicit rest sentinel leaves an action menu without a choice. */
        if (!state->motion.count) {
            const unsigned int start = props.controlled ? props.selected :
                props.default_selected;
            const unsigned int first = start < state->count ? start : FOCAL_FLUID_INDICATOR_REST;
            float initial[IND_CHANNELS] = {0, 0, 0, 0, 0};
            struct Focal_FluidSpringSet springs = indicator_springSet();
            Focal_FluidMotion_init(&state->motion, initial, IND_CHANNELS, &springs,
                                   0.25f, 0, state);
            Focal_FluidMotion_setPrecision(&state->motion, IND_P, 0.002f);
            state->selected = first;
            state->focus_shown = -1;
            state->hovered = -1;
            Focal_FluidIndicator_to(state, first, 1);
        } else if (props.controlled) {
            const int selection_changed = props.selected != state->selected;
            state->selected = props.selected;
            if (selection_changed && props.trigger == FOCAL_FLUID_INDICATOR_MANUAL)
                Focal_FluidIndicator_to(state, props.selected, 0);
        }
        if (!state->pressing && props.trigger != FOCAL_FLUID_INDICATOR_MANUAL)
            indicator_point(state, indicator_rest(state), 0);
        indicator_followFrame(state);
        indicator_remember(root_id.id, state);
        Focal_onCleanup(state, indicator_forget);
        FOCAL_LAYER(root_id,
            .layout = {
                .sizing = {props.width ? CLAY_SIZING_FIXED(props.width) : CLAY_SIZING_FIT(0),
                           props.vertical ? CLAY_SIZING_FIT(0) : CLAY_SIZING_FIXED(height)},
                .padding = CLAY_PADDING_ALL(padding),
                .childGap = gap,
                .childAlignment = {.y = CLAY_ALIGN_Y_CENTER},
            },
            .backgroundColor = track,
            .cornerRadius = CLAY_CORNER_RADIUS(radius),
            .interactive = true) {
            {
                /* The cells are a focus group's members: the arrow keys move
                 * between them, and the group reports the one they reach. */
                const Clay_ElementId group_id = FOCAL_ID("group");
                struct Focal_FocusGroupProps focus = {0};
                struct Focal_FocusGroup *group;
                focus.wraps = 1;
                focus.on_focus = indicator_focused;
                if (props.trigger != FOCAL_FLUID_INDICATOR_MANUAL) focus.on_select = indicator_selectMember;
                focus.context = state;
                /* The cells are declared after the group opens, so its
                 * preferred member is given from the frames' first pass on. */
                if (!props.no_focus && state->count &&
                    state->selected < state->count)
                    focus.preferred = state->cell_id[state->selected];
                state->group_id = group_id.id;
                group = Focal_FocusGroup_open(group_id, &focus, (Clay_LayoutConfig){
                    .sizing = {CLAY_SIZING_GROW(0), props.vertical ? CLAY_SIZING_FIT(0) : CLAY_SIZING_GROW(0)},
                    .layoutDirection = props.vertical ? CLAY_TOP_TO_BOTTOM : CLAY_LEFT_TO_RIGHT,
                    .childGap = gap,
                    .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}});
                state->group_ready = group != 0;
                if (group && state->count && state->selected < state->count &&
                    state->cell_id[state->selected])
                    group->remembered = state->cell_id[state->selected];
                /* The cells keep the container's shape in flow, and take the
                 * touches; the thumb and the labels float above them. The thumb
                 * must draw under the labels, and Clay paints the floating roots
                 * of one element after its flow in zIndex order, so both float:
                 * the thumb at 0 and the labels at 1. */
                for (i = 0; i < state->count; ++i) {
                    Clay_ElementId cell_id = FOCAL_IDI("cell", i);
                    if (props.vertical && i && props.items[i].separator_before) {
                        CLAY(FOCAL_IDI("separator", i), {
                            .layout = {.sizing = {CLAY_SIZING_FIXED(state->frames[i].width),
                                                 CLAY_SIZING_FIXED(INDICATOR_SEPARATOR)},
                                       .padding = {.left = INDICATOR_ITEM_PADDING, .right = INDICATOR_ITEM_PADDING},
                                       .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
                        }) {
                            CLAY(FOCAL_IDI("rule", i), {
                                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(1)}},
                                .backgroundColor = Focal_Fluid_withAlpha(text, 0.35f),
                            }) {}
                        }
                    }
                    FOCAL_LAYER(cell_id,
                        .layout = {
                            .sizing = {CLAY_SIZING_FIXED(state->frames[i].width),
                                       props.vertical ? CLAY_SIZING_FIXED(state->frames[i].height) : CLAY_SIZING_GROW(0)},
                        },
                        .interactive = true,
                        .focusable = state->props.items &&
                            !state->props.items[i].disabled) {}
                }
                state->thumb_id = FOCAL_ID("thumb").id;
                Focal_Content(FOCAL_ID("thumb"), indicator_thumb, state, (Clay_ElementDeclaration){
                    .layout = {.sizing = {CLAY_SIZING_FIXED(1), CLAY_SIZING_FIXED(1)}},
                    .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = 0},
                });
                const float label_inset = indicator_inset(state);
                for (i = 0; i < state->count; ++i) {
                    const struct Focal_FluidIndicatorItem *item = &props.items[i];
                    const Clay_Color label_color = item->disabled ? (Clay_Color){88, 92, 100, 255} :
                        state->active == i ? selected_text : text;
                    CLAY(FOCAL_IDI("label", i), {
                        .layout = {
                            .sizing = {CLAY_SIZING_FIXED(state->frames[i].width),
                                       CLAY_SIZING_FIXED(state->frames[i].height)},
                            .padding = {.left = props.vertical ? INDICATOR_ITEM_PADDING : 0},
                            .childAlignment = {.x = props.vertical ? CLAY_ALIGN_X_LEFT : CLAY_ALIGN_X_CENTER,
                                               .y = CLAY_ALIGN_Y_CENTER},
                        },
                        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                                     .offset = {state->frames[i].x - label_inset,
                                                state->frames[i].y - label_inset},
                                     .zIndex = 1},
                    }) {
                        if (props.draw_item) {
                            props.draw_item(props.context, i, label_color);
                        } else if (props.animate_labels) {
                            Focal_FluidText_draw(FOCAL_IDI("animated label", i), &labels[i], label_color);
                        } else {
                            const Clay_String label = Focal_Fluid_text(item->label ? item->label : item->value);
                            if (label.length) CLAY_TEXT(label, CLAY_TEXT_CONFIG({.fontSize = text_size,
                                .textColor = label_color, .wrapMode = CLAY_TEXT_WRAP_NONE}));
                        }
                    }
                }
                if (state->group_ready) Focal_FocusGroup_close();
            }
        }
        Focal_own(root_id.id, 0, indicator_move, indicator_place, state);
        if (props.trigger != FOCAL_FLUID_INDICATOR_MANUAL) {
            Focal_Gesture_attach(root_id.id, FOCAL_GESTURE_TAP, 0, indicator_tap, state);
            if (props.trigger != FOCAL_FLUID_INDICATOR_HOVER)
                Focal_Gesture_attach(root_id.id, FOCAL_GESTURE_PAN, 0, indicator_pan, state);
            if (props.trigger != FOCAL_FLUID_INDICATOR_PRESS)
                Focal_Gesture_attach(root_id.id, FOCAL_GESTURE_HOVER, 0, indicator_hover, state);
        }
    }
}
