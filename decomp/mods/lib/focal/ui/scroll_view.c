/* The scroll view component; the contract is in include/focal_scroll_view.h. */
#include "focal_scroll_view.h"
#include "ui_internal.h"

#define SCROLL_DEPTH 4
/* A still finger on the indicator's strip grabs it after this long (iOS
 * 18.6, focalized-ui/tests/ios_scroll_reference CONSTANTS.md, "Indicator
 * grabbing": a zero-duration press does not grab, a 50 ms hold does). */
#define INDICATOR_GRAB_MS 50.0f

static float magnitude(float value)
{
    return value < 0.0f ? -value : value;
}

/* Scroll views whose declarations are open, innermost last. */
static struct Focal_ScrollView *open_views[SCROLL_DEPTH];
/* Whether each open view's content element is still open. */
static uint8_t content_open[SCROLL_DEPTH];
static unsigned int open_depth;

static struct Focal_ScrollView *scroll_view_for_id(uint32_t id)
{
    const struct Focal_UI *ui = Focal_current();
    struct Focal_ScrollView *view = ui ? ui->scroll_views : 0;
    while (view && view->clip_id != id) view = view->next;
    return view;
}

static void scroll_view_cleanup(void *state)
{
    struct Focal_ScrollView *view = state;
    struct Focal_ScrollView **link = &Focal_current()->scroll_views;
    while (*link && *link != view) link = &(*link)->next;
    if (*link) *link = view->next;
}

/* The view declared last is first: an id finds that one. */
static void scroll_view_register(struct Focal_ScrollView *view)
{
    struct Focal_UI *ui = Focal_current();
    scroll_view_cleanup(view);
    view->next = ui->scroll_views;
    ui->scroll_views = view;
}

struct Focal_ScrollView *Focal_ScrollView_current(void)
{
    return open_depth ? open_views[open_depth - 1] : 0;
}

void Focal_ScrollView_observe(struct Focal_ScrollView *view,
                                uint32_t observer_id)
{
    if (view) view->observer_id = observer_id;
}

static uint16_t find(const struct Focal_UI *ui, uint32_t id)
{
    return id ? Focal_Layer_find(ui->tree, id) : FOCAL_LAYER_NONE;
}

/* The view's animations, on its clipping layer: the content's offset and
 * the indicator's opacity. */
enum { OFFSET_CHANNEL = 0, OPACITY_CHANNEL = 1 };

/* Give the table the flight the physics asked for, driving the content's
 * bounds origin. A refused one ends where it would have rested. */
static void hand_over(struct Focal_ScrollView *view, uint16_t clip)
{
    struct Focal_Flight flight;
    if (!Focal_ScrollPhysics_takeFlight(&view->physics, &flight)) return;
    if (Focal_animate(clip, OFFSET_CHANNEL, &flight) == 0) {
        (void)Focal_animationBind(clip, OFFSET_CHANNEL, view->content_id,
                                  view->style.horizontal ? FOCAL_ANIMATE_BOUNDS_ORIGIN_X :
                                      FOCAL_ANIMATE_BOUNDS_ORIGIN_Y,
                                  0.0f, 1.0f, 1.0f, 0.0f);
        return;
    }
    Focal_ScrollPhysics_caught(&view->physics,
                               Focal_ScrollPhysics_projectedRestOffset(&view->physics));
}

/* Stop a moving offset where the draw shows it: a finger takes it there.
 * Returns the speed it had. */
static float halt(struct Focal_ScrollView *view, uint16_t clip)
{
    float value = view->physics.offset, velocity = view->physics.velocity;
    if (!Focal_ScrollPhysics_moving(&view->physics)) return 0.0f;
    (void)Focal_animationStop(clip, OFFSET_CHANNEL, &value, &velocity);
    Focal_ScrollPhysics_caught(&view->physics, value);
    return velocity;
}

/* The indicator: a rounded bar filling its layer. Props: the scroll view. */
static void indicator(const void *props)
{
    const struct Focal_ScrollView *view = props;
    const float radius = view->style.indicator_width / 2.0f;
    CLAY(CLAY_ID("x70-ui-scroll-indicator"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
        .backgroundColor = view->style.indicator_color,
        .cornerRadius = CLAY_CORNER_RADIUS(radius)}) {}
}

/* Set the content's bounds origin and the indicator for the physics' offset,
 * and place the observer again. */
static void apply(struct Focal_UI *ui, struct Focal_ScrollView *view,
                  uint16_t clip)
{
    struct Focal_LayerTree *tree = ui->tree;
    uint16_t content = find(ui, view->content_id), bar, observer;
    struct Focal_ScrollIndicator shown;
    if (content != FOCAL_LAYER_NONE) {
        /* While it moves the draw writes the offset; the model holds where
         * it ends. */
        const float origin = Focal_ScrollPhysics_moving(&view->physics) ?
            Focal_ScrollPhysics_projectedRestOffset(&view->physics) : view->physics.offset;
        if (view->style.horizontal)
            Focal_Layer_setBoundsOrigin(tree, content, origin, 0.0f);
        else
            Focal_Layer_setBoundsOrigin(tree, content, 0.0f, origin);
        if (view->style.did_scroll)
            view->style.did_scroll(tree, view, view->style.scroll_context);
    }
    bar = find(ui, view->indicator_id);
    if (!view->style.horizontal && view->content_length > view->viewport_length &&
        view->style.indicator_width > 0.0f) {
        struct Focal_Flight fade;
        shown = Focal_ScrollPhysics_indicator(&view->physics, view->viewport_length,
                                                view->style.indicator_min_length,
                                                view->style.indicator_inset);
        bar = Focal_LayerLayout_host(&ui->layout, clip, view->indicator_id, 0,
                                    view->style.indicator_width, shown.length,
                                    indicator, view);
        if (bar != FOCAL_LAYER_NONE) {
            Focal_Layer_setFrame(tree, bar,
                                view->breadth - view->style.indicator_inset -
                                    view->style.indicator_width,
                                shown.position, view->style.indicator_width,
                                shown.length);
            if (view->style.indicator_persistent) {
                shown.opacity = 1.0f;
            } else if (Focal_ScrollPhysics_indicatorFlight(&view->physics, &fade)) {
                /* It holds, then fades, with no frames through the hold. */
                if ((!view->fading || view->faded_from != fade.start_ms) &&
                    Focal_animate(clip, OPACITY_CHANNEL, &fade) == 0) {
                    (void)Focal_animationBind(clip, OPACITY_CHANNEL, view->indicator_id,
                                              FOCAL_ANIMATE_OPACITY, 0.0f, 1.0f, 1.0f, 0.0f);
                    view->fading = 1;
                    view->faded_from = fade.start_ms;
                }
                shown.opacity = 0.0f;
            } else if (view->fading) {
                (void)Focal_animationStop(clip, OPACITY_CHANNEL, 0, 0);
                view->fading = 0;
            }
            Focal_Layer_setOpacity(tree, bar, shown.opacity);
        } else {
            ui->error = 1;
            ui->error_name = "Focal_ScrollView.bar";
        }
    } else if (bar != FOCAL_LAYER_NONE) {
        Focal_Layer_remove(tree, bar);
    }
    /* A release can reach REST without changing offset. Picker observers
     * still need that placement to snap the row under their center mark. */
    if (view->placed_offset != view->physics.offset ||
        view->placed_phase != view->physics.phase || !view->placed) {
        view->placed_offset = view->physics.offset;
        view->placed_phase = view->physics.phase;
        view->placed = 1;
        observer = find(ui, view->observer_id);
        if (observer != FOCAL_LAYER_NONE) Focal_setNeedsPlace(observer);
    }
}

/* A layer's extent along the view's axis, and across it. */
static float length_of(const struct Focal_ScrollView *view, const struct Focal_Layer *layer)
{
    return view->style.horizontal ? layer->model.width : layer->model.height;
}
static float breadth_of(const struct Focal_ScrollView *view, const struct Focal_Layer *layer)
{
    return view->style.horizontal ? layer->model.height : layer->model.width;
}

static int show_focus(struct Focal_UI *ui, struct Focal_ScrollView *view,
                      int immediate, uint32_t now_ms);

enum { REVEAL_ANIMATED = 1, REVEAL_IMMEDIATE };

/* After a pass: take the viewport and content sizes as laid out, and show
 * a member focused since the view was last placed. */
static int place(void *state, uint16_t clip, double now_ms)
{
    struct Focal_UI *ui = Focal_current();

    struct Focal_ScrollView *view = state;
    const struct Focal_Layer *layer = &ui->tree->layers[clip];
    uint16_t content = find(ui, view->content_id);
    float viewport_length = length_of(view, layer);
    float content_length = content != FOCAL_LAYER_NONE ?
        length_of(view, &ui->tree->layers[content]) : 0.0f;
    const int first = !view->started;
    struct Focal_AnimationValue recorded;
    view->breadth = breadth_of(view, layer);
    if (!view->started) {
        Focal_ScrollPhysics_reset(&view->physics, 0.0f, viewport_length, content_length);
        view->started = 1;
    } else if (viewport_length != view->viewport_length ||
               content_length != view->content_length) {
        Focal_ScrollPhysics_resize(&view->physics, viewport_length, content_length);
        hand_over(view, clip);
    }
    view->viewport_length = viewport_length;
    view->content_length = content_length;
    /* A page kept underneath loses its layers' animations: what was moving
     * is where it was headed when the page comes back. */
    if (Focal_ScrollPhysics_moving(&view->physics) && !view->physics.requested &&
        !Focal_animationValue(clip, OFFSET_CHANNEL, &recorded))
        Focal_ScrollPhysics_caught(&view->physics,
                                   Focal_ScrollPhysics_projectedRestOffset(&view->physics));
    /* The indicator's hold counts from the owner's next step. */
    if (view->physics.phase == FOCAL_SCROLL_REST && view->physics.motion_time_pending)
        Focal_startMotion(clip);
    apply(ui, view, clip);
    if (view->reveal_focus) {
        /* A member that is still not laid out has nothing to show, and
         * asking again would keep the frame from settling. */
        const int immediate = first || view->reveal_focus == REVEAL_IMMEDIATE;
        view->reveal_focus = 0;
        (void)show_focus(ui, view, immediate, (uint32_t)now_ms);
    }
    return 0;
}

/* Once a frame while the offset flies (its flight is followed), when a
 * flight ends, and after input: follow what the draw shows, and lay the
 * indicator and the observer out for it. A record at rest goes, so the
 * tables go once nothing moves. */
static int move(void *state, uint16_t clip, double now_ms)
{
    struct Focal_UI *ui = Focal_current();

    struct Focal_ScrollView *view = state;
    struct Focal_AnimationValue value;
    const int recorded = Focal_animationValue(clip, OFFSET_CHANNEL, &value);
    if (!Focal_ScrollPhysics_shown(&view->physics, recorded ? &value : 0, now_ms) &&
        recorded && value.phase == FOCAL_ANIMATION_REST)
        Focal_animationRemove(clip, OFFSET_CHANNEL);
    hand_over(view, clip);
    apply(ui, view, clip);
    if (view->fading && Focal_animationValue(clip, OPACITY_CHANNEL, &value) &&
        value.phase == FOCAL_ANIMATION_REST)
        Focal_animationRemove(clip, OPACITY_CHANNEL);
    return 0;
}

/* The length the indicator travels along. */
static float indicator_track(const struct Focal_ScrollView *view)
{
    return view->viewport_length - 2.0f * view->style.indicator_inset;
}

/* The finger pan: the content follows the finger (sampled at presentation)
 * and keeps its momentum when released. */
static int pan(void *context, const struct Focal_Gesture *gesture) {
    struct Focal_UI *ui = Focal_current();
    struct Focal_ScrollView *view = context;
    uint16_t clip = find(ui, view->clip_id);
    const int horizontal = view->style.horizontal;
    const float along = horizontal ? gesture->translation_x : gesture->translation_y;
    const float across = horizontal ? gesture->translation_y : gesture->translation_x;
    if (clip == FOCAL_LAYER_NONE) return 0;
    switch (gesture->phase) {
    case FOCAL_GESTURE_SHOULD_RECEIVE:
        /* A finger on a coasting view stops it; the touch is the view's, not
         * the row's under it, unless the view had all but stopped. */
        switch (Focal_ScrollPhysics_catch(&view->physics)) {
        case 0: return 1;
        case 2:
            if (Focal_ScrollPhysics_tail(halt(view, clip))) {
                Focal_startMotion(clip);
                return 1;
            }
            break;
        default: break;
        }
        Focal_startMotion(clip);
        return FOCAL_GESTURE_RECEIVE_HOLDS_CONTENT;
    case FOCAL_GESTURE_SHOULD_BEGIN:
        /* Along the axis only: a start across it is left to the pans around
         * it. Vertical views take a diagonal start. */
        /* Screen-coordinate subtraction can round the two equal legs of a
         * diagonal differently. Keep that rounding inside the vertical tie. */
        return horizontal ? magnitude(along) > magnitude(across) + 0.001f :
            magnitude(along) + 0.001f >= magnitude(across);
    case FOCAL_GESTURE_BEGAN:
        /* Catching a moving list stops it where it is; the travel past the
         * threshold moves the content from the next presented position. */
        halt(view, clip);
        view->pan_pending = FOCAL_PAN_FINGER;
        if (view->physics.phase != FOCAL_SCROLL_DRAG)
            Focal_ScrollPhysics_drag(&view->physics, 0.0f);
        break;
    case FOCAL_GESTURE_CHANGED:
        halt(view, clip);
        Focal_ScrollPhysics_drag(&view->physics,
                                   horizontal ? gesture->presented_x : gesture->presented_y);
        break;
    case FOCAL_GESTURE_ENDED:
        Focal_ScrollPhysics_drag(&view->physics, along);
        Focal_ScrollPhysics_release(&view->physics,
                                      horizontal ? gesture->velocity_x : gesture->velocity_y);
        break;
    case FOCAL_GESTURE_CANCELED:
        Focal_ScrollPhysics_release(&view->physics, 0.0f);
        break;
    default:
        return 0;
    }
    hand_over(view, clip);
    Focal_startMotion(clip);
    return 1;
}

/* A long press on the indicator's strip scrubs: the content follows the
 * indicator along its track. */
static int scrub(void *context, const struct Focal_Gesture *gesture) {
    struct Focal_UI *ui = Focal_current();
    struct Focal_ScrollView *view = context;
    uint16_t clip = find(ui, view->clip_id);
    float strip = view->breadth - view->style.indicator_inset - view->style.indicator_width;
    if (clip == FOCAL_LAYER_NONE) return 0;
    switch (gesture->phase) {
    case FOCAL_GESTURE_SHOULD_RECEIVE:
        return view->content_length > view->viewport_length &&
            view->style.indicator_width > 0.0f &&
            gesture->local_x >= strip && gesture->local_x < view->breadth &&
            gesture->local_y >= 0.0f && gesture->local_y < view->viewport_length;
    case FOCAL_GESTURE_BEGAN:
        halt(view, clip);
        view->pan_pending = 1;
        Focal_ScrollPhysics_scrubBegin(&view->physics);
        break;
    case FOCAL_GESTURE_CHANGED:
        Focal_ScrollPhysics_scrub(&view->physics, gesture->translation_y,
                                    indicator_track(view), 0.0f);
        break;
    case FOCAL_GESTURE_ENDED:
    case FOCAL_GESTURE_CANCELED:
        Focal_ScrollPhysics_scrubEnd(&view->physics,
            gesture->phase == FOCAL_GESTURE_ENDED ? gesture->velocity_y : 0.0f,
            indicator_track(view));
        break;
    default:
        return 0;
    }
    hand_over(view, clip);
    Focal_startMotion(clip);
    return 1;
}

struct Focal_ScrollView *Focal_ScrollView_open(
    Clay_ElementId id, const struct Focal_ScrollViewStyle *style,
    Clay_LayoutConfig layout)
{
    struct Focal_UI *ui = Focal_current();
    struct Focal_ScrollView *view;
    Clay_ElementId content = {.id = Focal_childID(id.id, 1)};
    if (!ui) return 0;
    if (open_depth == SCROLL_DEPTH) {
        ui->error = 1;
        ui->error_name = "Focal_ScrollView.depth";
        return 0;
    }
    FOCAL_COMPONENT(ScrollView) {
        FOCAL_KEYED(id.id) {
            view = FOCAL_STATE(struct Focal_ScrollView);
        }
    }
    if (!view) return 0;
    view->style = *style;
    view->clip_id = id.id;
    view->content_id = content.id;
    view->indicator_id = Focal_childID(id.id, 2);
    scroll_view_register(view);
    Focal_onCleanup(view, scroll_view_cleanup);

    Focal_LayerLayout_openInline(id);
    Clay__ConfigureOpenElement((Clay_ElementDeclaration){
        .layer = true, .layout = layout,
        .clip = {.horizontal = style->horizontal != 0, .vertical = !style->horizontal},
        .interactive = true});
    Focal_LayerLayout_openInline(content);
    Clay__ConfigureOpenElement((Clay_ElementDeclaration){
        .layer = true,
        .layout = style->horizontal ?
            (Clay_LayoutConfig){.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_GROW(0)},
                                .layoutDirection = CLAY_LEFT_TO_RIGHT} :
            (Clay_LayoutConfig){.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                                .layoutDirection = CLAY_TOP_TO_BOTTOM}});
    open_views[open_depth] = view;
    content_open[open_depth] = 1;
    ++open_depth;
    Focal_own(id.id, 0, move, place, view);
    view->pan = 0;
    if (!style->key_only) {
        view->pan = Focal_Gesture_attach(id.id, FOCAL_GESTURE_PAN,
                                         FOCAL_GESTURE_DELAYS_CONTENT, pan, view);
        if (!style->horizontal)
            Focal_Gesture_minimumDuration(
                Focal_Gesture_attach(id.id, FOCAL_GESTURE_LONG_PRESS, 0, scrub, view),
                INDICATOR_GRAB_MS);
    }
    return view;
}

void Focal_ScrollView_endContent(void)
{
    if (!open_depth || !content_open[open_depth - 1]) return;
    content_open[open_depth - 1] = 0;
    Clay__CloseElement();
    Focal_LayerLayout_closeInline();
}

void Focal_ScrollView_close(void)
{
    if (!open_depth) return;
    if (content_open[open_depth - 1]) {
        Clay__CloseElement();
        Focal_LayerLayout_closeInline();
    }
    Clay__CloseElement();
    Focal_LayerLayout_closeInline();
    --open_depth;
}

struct Focal_ScrollWindow Focal_ScrollView_window(
    const struct Focal_ScrollView *view)
{
    struct Focal_ScrollWindow window;
    float rest = Focal_ScrollPhysics_projectedRestOffset(&view->physics);
    window.visible_start = view->physics.offset;
    window.visible_end = view->physics.offset + view->viewport_length;
    window.motion_start = rest;
    window.motion_end = rest + view->viewport_length;
    window.direction = rest > view->physics.offset ? 1 :
        rest < view->physics.offset ? -1 : 0;
    return window;
}

void Focal_ScrollView_drive(struct Focal_ScrollView *view, uint32_t layer_id,
                            enum Focal_AnimatedProperty property, float offset,
                            float scale, float minimum, float maximum)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return; }
    const uint16_t clip = find(ui, view->clip_id);
    if (clip != FOCAL_LAYER_NONE && Focal_ScrollPhysics_moving(&view->physics))
        (void)Focal_animationBind(clip, OFFSET_CHANNEL, layer_id, property, offset, scale,
                                  minimum, maximum);
}

void Focal_ScrollView_pin(struct Focal_ScrollView *view, uint32_t layer_id)
{
    Focal_ScrollView_drive(view, layer_id,
        view->style.horizontal ? FOCAL_ANIMATE_POSITION_X : FOCAL_ANIMATE_POSITION_Y,
        -Focal_ScrollPhysics_projectedRestOffset(&view->physics), 1.0f, 1.0f, 0.0f);
}

int Focal_ScrollView_takeSettledPan(struct Focal_ScrollView *view)
{
    if (view->physics.phase != FOCAL_SCROLL_REST || !view->pan_pending) return 0;
    view->pan_pending = 0;
    return 1;
}

/* With still frames (Focal_setStillFrames) no later frame moves the view,
 * and with reduced motion (MENU ANIMATIONS OFF) none should: the scroll just
 * asked for is at its target, as an immediate one is. */
static int lands(const struct Focal_UI *ui, struct Focal_ScrollView *view,
                 uint32_t now_ms)
{
    if ((!ui->still_frames && !ui->reduced_motion) ||
        view->physics.phase != FOCAL_SCROLL_FOCUS) return 0;
    Focal_ScrollView_scrollTo(view, view->physics.target, 1, now_ms);
    return 1;
}

void Focal_ScrollView_reveal(struct Focal_ScrollView *view,
                               float start, float end, float margin,
                               uint32_t now_ms)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return; }
    uint16_t clip = find(ui, view->clip_id);
    view->pan_pending = 0;
    Focal_ScrollPhysics_revealWithInertia(&view->physics, start, end, margin,
                                              now_ms);
    if (lands(ui, view, now_ms)) return;
    if (clip != FOCAL_LAYER_NONE) {
        hand_over(view, clip);
        Focal_startMotion(clip);
    }
}

/* Scroll the least distance that shows the focused member, as last laid
 * out, with what lies between it and the group's members on either side (a
 * heading above it, the top of the content above the first) as far as a
 * viewport holds, and the style's focus margin: animated, or at once with
 * `immediate`. 0 when focus is not on a member laid out in the content. */
static int show_focus(struct Focal_UI *ui, struct Focal_ScrollView *view,
                      int immediate, uint32_t now_ms)
{
    const int horizontal = view->style.horizontal;
    const float viewport = view->viewport_length, margin = view->style.focus_margin;
    uint16_t content = find(ui, view->content_id);
    struct Focal_LayerMap map;
    float start, end, before, after, origin, scale, offset;
    if (content == FOCAL_LAYER_NONE ||
        !Focal__focusedSpan(ui, horizontal, &start, &end, &before, &after)) return 0;
    /* Into the content's coordinates along the axis. */
    Focal_Layer_contentMap(ui->tree, content, &map);
    origin = horizontal ? map.x : map.y;
    scale = horizontal ? map.scale_x : map.scale_y;
    if (!(scale > 0.0f)) return 0;
    start = (start - origin) / scale;
    end = (end - origin) / scale;
    before = before > -FOCAL_SPAN_NONE ? (before - origin) / scale : 0.0f;
    after = after < FOCAL_SPAN_NONE ? (after - origin) / scale : view->content_length;
    /* The member stays whole: its neighbors' gaps give way to it. */
    if (before < end - viewport) before = end - viewport;
    if (after > before + viewport) after = before + viewport;
    if (before > start) before = start;
    if (after < end) after = end;
    if (!immediate) {
        Focal_ScrollView_reveal(view, before, after, margin, now_ms);
        return 1;
    }
    offset = view->physics.offset;
    if (before - margin < offset) offset = before - margin;
    else if (after + margin > offset + viewport) offset = after + margin - viewport;
    if (offset != view->physics.offset) Focal_ScrollView_scrollTo(view, offset, 1, now_ms);
    return 1;
}

void Focal__revealFocus(struct Focal_UI *ui)
{
    const struct Focal_LayerTree *tree = ui->tree;
    uint16_t index;
    uint32_t below = 0;
    /* A layer that takes focus as itself keeps its own rows in view. */
    if (ui->focus_element == ui->focus_layer_id) return;
    for (index = find(ui, ui->focus_layer_id); index < tree->count;
         index = tree->layers[index].model.parent) {
        struct Focal_ScrollView *view = scroll_view_for_id(tree->layers[index].model.id);
        /* The nearest view whose content holds the group, not one the group
         * floats over after its content. */
        if (view && below == view->content_id) {
            uint16_t clip = find(ui, view->clip_id);
            if (clip == FOCAL_LAYER_NONE) return;
            if (ui->layout.running != FOCAL_LAYER_NONE || !view->started ||
                !show_focus(ui, view, 0, (uint32_t)ui->now_ms)) {
                if (!view->reveal_focus) view->reveal_focus = REVEAL_ANIMATED;
                Focal_setNeedsPlace(clip);
            }
            return;
        }
        below = tree->layers[index].model.id;
    }
}

void Focal_ScrollView_center(struct Focal_ScrollView *view,
                               float start, float end, uint32_t now_ms)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return; }
    uint16_t clip = find(ui, view->clip_id);
    view->pan_pending = 0;
    Focal_ScrollPhysics_scrollTo(&view->physics,
                                    (start + end - view->viewport_length) / 2.0f,
                                    now_ms);
    if (lands(ui, view, now_ms)) return;
    if (clip != FOCAL_LAYER_NONE) {
        hand_over(view, clip);
        Focal_startMotion(clip);
    }
}

int Focal_ScrollView_follow(struct Focal_ScrollView *view,
                              const struct Focal_Gesture *gesture)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return 0; }
    /* A view declared after the pan began starts dragging from where the
     * finger then was relative to its touch-down, as its own pan would. */
    if ((gesture->phase == FOCAL_GESTURE_CHANGED || gesture->phase == FOCAL_GESTURE_ENDED) &&
        view->physics.phase != FOCAL_SCROLL_DRAG) {
        struct Focal_Gesture began = *gesture;
        began.phase = FOCAL_GESTURE_BEGAN;
        (void)pan(view, &began);
    }
    return pan(view, gesture);
}

int Focal_ScrollView_followID(uint32_t id,
                              const struct Focal_Gesture *gesture)
{
    struct Focal_ScrollView *view = scroll_view_for_id(id);
    return view ? Focal_ScrollView_follow(view, gesture) : 0;
}

int Focal_ScrollView_dragToID(uint32_t id, float offset, double now_ms)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return 0; }
    struct Focal_ScrollView *view = scroll_view_for_id(id);
    if (!view || !view->started) return 0;
    const uint16_t clip = find(ui, view->clip_id);
    if (clip == FOCAL_LAYER_NONE) return 0;
    struct Focal_ScrollPhysics *physics = &view->physics;
    (void)now_ms;
    if (physics->phase != FOCAL_SCROLL_DRAG) {
        halt(view, clip);
        view->pan_pending = FOCAL_PAN_FINGER;
        Focal_ScrollPhysics_follow(physics, 0);
    }
    Focal_ScrollPhysics_follow(physics, physics->drag_translation + physics->drag_origin - offset);
    Focal_startMotion(clip);
    return 1;
}

void Focal_ScrollView_releaseID(uint32_t id, float velocity)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return; }
    struct Focal_ScrollView *view = scroll_view_for_id(id);
    if (!view || view->physics.phase != FOCAL_SCROLL_DRAG) return;
    const uint16_t clip = find(ui, view->clip_id);
    if (clip == FOCAL_LAYER_NONE) return;
    Focal_ScrollPhysics_release(&view->physics, velocity);
    hand_over(view, clip);
    Focal_startMotion(clip);
}

void Focal_ScrollView_scrollTo(struct Focal_ScrollView *view,
                                  float offset, int immediate, uint32_t now_ms)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return; }
    uint16_t clip = find(ui, view->clip_id);
    view->pan_pending = 0;
    if (immediate) {
        if (clip != FOCAL_LAYER_NONE) halt(view, clip);
        Focal_ScrollPhysics_reset(&view->physics, offset, view->viewport_length,
                                    view->content_length);
        /* During declaration the view's own placement applies its new offset.
         * Hosting the indicator here would nest a layout pass inside Clay. */
        if (clip != FOCAL_LAYER_NONE && ui->layout.running == FOCAL_LAYER_NONE)
            apply(ui, view, clip);
        return;
    }
    Focal_ScrollPhysics_scrollTo(&view->physics, offset, now_ms);
    if (lands(ui, view, now_ms)) return;
    if (clip != FOCAL_LAYER_NONE) {
        hand_over(view, clip);
        Focal_startMotion(clip);
    }
}

int Focal_ScrollView_metrics(uint32_t id, struct Focal_ScrollMetrics *metrics)
{
    struct Focal_UI *ui = Focal_current();
    *metrics = (struct Focal_ScrollMetrics){0};
    if (!ui) { Focal_contextError(); return 0; }
    const struct Focal_ScrollView *view = scroll_view_for_id(id);
    if (!view || !view->started) return 0;
    uint16_t clip = Focal_Layer_find(ui->tree, view->clip_id);
    if (clip == FOCAL_LAYER_NONE) return 0;
    struct Focal_LayerMap map;
    Focal_Layer_frameMap(ui->tree, clip, &map);
    metrics->viewport = (Clay_BoundingBox){map.x, map.y,
        ui->tree->layers[clip].model.width, ui->tree->layers[clip].model.height};
    metrics->offset = view->physics.offset;
    metrics->rest_offset = Focal_ScrollPhysics_projectedRestOffset(&view->physics);
    metrics->phase = (enum Focal_ScrollPhase)view->physics.phase;
    uint16_t indicator = Focal_Layer_find(ui->tree, view->indicator_id);
    if (indicator != FOCAL_LAYER_NONE) {
        Focal_Layer_frameMap(ui->tree, indicator, &map);
        metrics->indicator = (Clay_BoundingBox){map.x, map.y,
            ui->tree->layers[indicator].model.width, ui->tree->layers[indicator].model.height};
    }
    return 1;
}

int Focal_ScrollView_scrollToID(uint32_t id, float offset, int immediate,
                                uint32_t now_ms)
{
    struct Focal_ScrollView *view = scroll_view_for_id(id);
    if (!view) return 0;
    Focal_ScrollView_scrollTo(view, offset, immediate, now_ms);
    return 1;
}

float Focal_ScrollView_scrollByID(uint32_t id, float delta, uint32_t now_ms)
{
    struct Focal_ScrollView *view = scroll_view_for_id(id);
    if (!view || !view->started) return 0.0f;
    Focal_ScrollView_scrollTo(view, Focal_ScrollPhysics_restOffset(&view->physics) + delta,
                              0, now_ms);
    return Focal_ScrollPhysics_restOffset(&view->physics);
}

int Focal_ScrollView_revealID(uint32_t id, float start, float end, float margin,
                              uint32_t now_ms)
{
    struct Focal_ScrollView *view = scroll_view_for_id(id);
    if (!view) return 0;
    Focal_ScrollView_reveal(view, start, end, margin, now_ms);
    return 1;
}

void Focal_ScrollView_revealFocusNow(uint32_t id)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return; }
    struct Focal_ScrollView *view = scroll_view_for_id(id);
    if (!view) return;
    if (view->started && ui->layout.running == FOCAL_LAYER_NONE &&
        show_focus(ui, view, 1, (uint32_t)ui->now_ms)) return;
    view->reveal_focus = REVEAL_IMMEDIATE;
    const uint16_t clip = find(ui, view->clip_id);
    if (clip != FOCAL_LAYER_NONE) Focal_setNeedsPlace(clip);
}
