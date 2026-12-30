#include "../fluid_kit_internal.h"
#include "../core/FluidMath.h"
#include "focal_gesture.h"
#include "focal_scroll_view.h"

/* Drag: one sheet that follows a finger along its axis and settles on the
 * nearest of its snap points, from Fluid Kit's `drag/index.ts` (MIT,
 * Copyright (c) 2026 Mikhail Mogilnikov). Under the finger it follows
 * exactly; past its bounds it pulls back like rubber. It settles on a spring
 * that keeps the release's speed, so a flick reaches a far point and a slow
 * drag the near one. With a `follow` spring it chases the finger instead. */

#define DRAG_SNAPS 8u
#define DRAG_PRECISION 0.25f
/* Where an unbounded drag may go: far past any screen. */
#define DRAG_UNBOUNDED 100000.0f

enum { DRAG_X, DRAG_Y, DRAG_CHANNELS };

static float drag_rubberband(const struct Focal_FluidDragState *state)
{
    return state->props.physics ? fluid_max(0, state->props.physics->rubberband) :
        FOCAL_FLUID_DRAG_RUBBERBAND;
}

static float drag_deceleration(const struct Focal_FluidDragState *state)
{
    return state->props.physics ? state->props.physics->deceleration : FOCAL_FLUID_DRAG_DECELERATION;
}

/* The snap points as offsets, from `points` or from `snaps` along the axis. */
static void drag_point(const struct Focal_FluidDragProps *props, unsigned int i,
                       struct Focal_FluidDragPoint *out)
{
    out->x = out->y = 0.0f;
    if (props->points) {
        if (props->axis != FOCAL_FLUID_DRAG_VERTICAL) out->x = props->points[i].x;
        if (props->axis != FOCAL_FLUID_DRAG_HORIZONTAL) out->y = props->points[i].y;
        return;
    }
    if (!props->snaps) return;
    if (props->axis == FOCAL_FLUID_DRAG_VERTICAL)
        out->y = (float)props->snaps[i];
    else
        out->x = (float)props->snaps[i];
}

/* The snap points as points, whichever way they were given. */
static unsigned int drag_points(const struct Focal_FluidDragProps *props,
                                struct Focal_FluidDragPoint *out,
                                unsigned int capacity)
{
    unsigned int i, count = props->snap_count < capacity ? props->snap_count : capacity;
    for (i = 0; i < count; ++i) drag_point(props, i, &out[i]);
    return count;
}

/* The range it moves within: the props' bounds for an axis, or the snap
 * points' extent. */
static void drag_range(const struct Focal_FluidDragState *state, int axis,
                       float *low, float *high)
{
    const struct Focal_FluidDragProps *props = &state->props;
    const float given_low = axis ? props->bounds.low_y : props->bounds.low_x;
    const float given_high = axis ? props->bounds.high_y : props->bounds.high_x;
    unsigned int i;
    if (props->axis == (axis ? FOCAL_FLUID_DRAG_HORIZONTAL : FOCAL_FLUID_DRAG_VERTICAL)) {
        *low = *high = 0;
        return;
    }
    if (given_low != given_high) {
        *low = given_low;
        *high = given_high;
        if (*low > *high) {
            const float swap = *low;
            *low = *high;
            *high = swap;
        }
        return;
    }
    if (!props->snap_count) {
        *low = -DRAG_UNBOUNDED;
        *high = DRAG_UNBOUNDED;
        return;
    }
    *low = *high = 0.0f;
    for (i = 0; i < props->snap_count; ++i) {
        struct Focal_FluidDragPoint point;
        const float v = (drag_point(props, i, &point), axis ? point.y : point.x);
        if (i == 0 || v < *low) *low = v;
        if (i == 0 || v > *high) *high = v;
    }
}

/* A pull where it shows, stretched past its bounds like rubber. */
static struct Focal_FluidDragPoint drag_stretch(const struct Focal_FluidDragState *state,
                                                struct Focal_FluidDragPoint raw)
{
    struct Focal_FluidDragPoint shown = raw;
    const float rubberband = drag_rubberband(state);
    float low, high;
    drag_range(state, 0, &low, &high);
    if (raw.x < low)
        shown.x = low - Focal_FluidDragBand(low - raw.x, state->sheet_width,
                                            rubberband);
    else if (raw.x > high)
        shown.x = high + Focal_FluidDragBand(raw.x - high, state->sheet_width,
                                             rubberband);
    drag_range(state, 1, &low, &high);
    if (raw.y < low)
        shown.y = low - Focal_FluidDragBand(low - raw.y, state->sheet_height,
                                            rubberband);
    else if (raw.y > high)
        shown.y = high + Focal_FluidDragBand(raw.y - high, state->sheet_height,
                                             rubberband);
    return shown;
}

/* The pull that put a shown, stretched position there: caught past its
 * bounds, it is not pulled back. */
static struct Focal_FluidDragPoint drag_unstretch(const struct Focal_FluidDragState *state,
                                                  struct Focal_FluidDragPoint shown)
{
    struct Focal_FluidDragPoint raw = shown;
    const float rubberband = drag_rubberband(state);
    float low, high;
    if (!rubberband) return raw;
    drag_range(state, 0, &low, &high);
    if (shown.x < low)
        raw.x = low - Focal_FluidDragUnband(low - shown.x, state->sheet_width,
                                            rubberband);
    else if (shown.x > high)
        raw.x = high + Focal_FluidDragUnband(shown.x - high, state->sheet_width,
                                             rubberband);
    drag_range(state, 1, &low, &high);
    if (shown.y < low)
        raw.y = low - Focal_FluidDragUnband(low - shown.y, state->sheet_height,
                                            rubberband);
    else if (shown.y > high)
        raw.y = high + Focal_FluidDragUnband(shown.y - high, state->sheet_height,
                                             rubberband);
    return raw;
}

static struct Focal_FluidDragPoint drag_clamp(const struct Focal_FluidDragState *state,
                                              struct Focal_FluidDragPoint point)
{
    float low, high;
    drag_range(state, 0, &low, &high);
    if (point.x < low) point.x = low;
    if (point.x > high) point.x = high;
    drag_range(state, 1, &low, &high);
    if (point.y < low) point.y = low;
    if (point.y > high) point.y = high;
    return point;
}

/* A drag's own spring set: the settling spring, or the follow spring while
 * it chases the finger. */
static struct Focal_FluidSpringSet drag_springs(const struct Focal_FluidDragState *state,
                                                int follow)
{
    struct Focal_FluidSpringSet set = {0};
    if (follow) set.shared = state->props.follow;
    else if (state->props.physics && state->props.physics->spring.duration > 0)
        set.shared = state->props.physics->spring;
    else set.shared = Focal_FluidDragSpring();
    return set;
}

static void drag_write(struct Focal_FluidDragState *state,
                       struct Focal_FluidDragPoint position,
                       struct Focal_FluidDragPoint velocity)
{
    state->offset = position;
    state->velocity = velocity;
    if (state->props.on_move)
        state->props.on_move(state->props.context, position, velocity);
}

/* Head for `target` at `velocity`, on the settling spring, or there at
 * once. */
static void drag_settle(struct Focal_FluidDragState *state,
                        struct Focal_FluidDragPoint target,
                        struct Focal_FluidDragPoint velocity, int instant)
{
    const float values[DRAG_CHANNELS] = {target.x, target.y};
    state->goal = target;
    state->settling = 1;
    state->following = 0;
    if (instant) {
        const int was = state->motion.moving;
        Focal_FluidMotion_rest(&state->motion, values, 0);
        state->settling = 0;
        drag_write(state, target, (struct Focal_FluidDragPoint){0, 0});
        if (was && state->props.on_rest) state->props.on_rest(state->props.context);
        return;
    }
    Focal_FluidMotion_setVelocity(&state->motion, DRAG_X, velocity.x);
    Focal_FluidMotion_setVelocity(&state->motion, DRAG_Y, velocity.y);
    {
        const struct Focal_FluidSpringSet springs = drag_springs(state, 0);
        Focal_FluidMotion_to(&state->motion, values, &springs, Focal_nowMs());
    }
}

static void drag_finish_scroll(struct Focal_FluidDragState *state, float velocity)
{
    if (!state->scroll_driven) return;
    state->scroll_driven = 0;
    Focal_ScrollView_releaseID(state->props.scroll_id, velocity);
}

void Focal_FluidDrag_to(struct Focal_FluidDragState *state, unsigned int index,
                        int instant)
{
    struct Focal_FluidDragPoint target;
    if (!state || !state->props.snap_count) return;
    if (index >= state->props.snap_count) index = state->props.snap_count - 1u;
    drag_finish_scroll(state, 0);
    state->tracking = state->started = state->caught = 0;
    state->snap = index;
    drag_point(&state->props, index, &target);
    drag_settle(state, target, state->velocity, instant);
    Focal_setNeedsPlace(Focal_Layer_index(state->sheet_id));
}

void Focal_FluidDrag_at(struct Focal_FluidDragState *state,
                        struct Focal_FluidDragPoint target, int instant)
{
    if (!state) return;
    drag_finish_scroll(state, 0);
    state->tracking = state->started = state->caught = 0;
    state->snap = (unsigned int)-1;
    drag_settle(state, drag_clamp(state, target), state->velocity, instant);
    Focal_setNeedsPlace(Focal_Layer_index(state->sheet_id));
}

/* The axis a pan may start along, as upstream's slop test. */
static int drag_accepts(const struct Focal_FluidDragState *state,
                        const struct Focal_Gesture *gesture)
{
    const float dx = gesture->translation_x, dy = gesture->translation_y;
    switch (state->props.axis) {
    case FOCAL_FLUID_DRAG_HORIZONTAL:
        return fluid_abs(dx) >= fluid_abs(dy);
    case FOCAL_FLUID_DRAG_VERTICAL:
        return fluid_abs(dy) >= fluid_abs(dx);
    default:
        return 1;
    }
}

/* Whether the finger went down in the scroll area, for a sheet that has one. */
static int drag_in_scroll(const struct Focal_FluidDragState *state,
                          float screen_x, float screen_y)
{
    struct Focal_ScrollMetrics metrics;
    if (state->props.axis == FOCAL_FLUID_DRAG_BOTH || !state->props.scroll_id ||
        !Focal_ScrollView_metrics(state->props.scroll_id, &metrics)) return 0;
    return screen_x >= metrics.viewport.x && screen_y >= metrics.viewport.y &&
        screen_x < metrics.viewport.x + metrics.viewport.width &&
        screen_y < metrics.viewport.y + metrics.viewport.height;
}

static struct Focal_FluidDragPoint drag_velocity(const struct Focal_FluidDragState *state,
    const struct Focal_Gesture *gesture)
{
    return (struct Focal_FluidDragPoint){
        state->props.axis != FOCAL_FLUID_DRAG_VERTICAL ? gesture->velocity_x : 0,
        state->props.axis != FOCAL_FLUID_DRAG_HORIZONTAL ? gesture->velocity_y : 0,
    };
}

static int drag_follow_pointer(struct Focal_FluidDragState *state,
                               const struct Focal_Gesture *gesture)
{
    struct Focal_FluidDragPoint raw = state->begin;
    if (state->props.axis != FOCAL_FLUID_DRAG_VERTICAL) raw.x += gesture->translation_x;
    if (state->props.axis != FOCAL_FLUID_DRAG_HORIZONTAL) raw.y += gesture->translation_y;
    const struct Focal_FluidDragPoint velocity = drag_velocity(state, gesture);
    const int vertical = state->props.axis == FOCAL_FLUID_DRAG_VERTICAL;
    int list_moving = 0;
    if (state->in_scroll) {
        float *along = vertical ? &raw.y : &raw.x;
        float open, high;
        drag_range(state, vertical, &open, &high);
        const struct Focal_FluidDragHandoff handoff =
            Focal_FluidDragHandoff(*along, open, state->scroll_origin);
        if (handoff.scroll > 0 || state->scroll_driven)
            state->scroll_driven = Focal_ScrollView_dragToID(state->props.scroll_id,
                handoff.scroll, gesture->time_ms);
        if (state->scroll_driven) {
            *along = handoff.sheet;
            list_moving = handoff.scroll > 0 ||
                (handoff.sheet == open && (vertical ? velocity.y : velocity.x) < 0);
        }
    }
    const struct Focal_FluidDragPoint shown = drag_stretch(state, raw);
    if (shown.x == state->pointer_target.x && shown.y == state->pointer_target.y)
        return list_moving;
    if (state->following) {
        const float values[DRAG_CHANNELS] = {shown.x, shown.y};
        const struct Focal_FluidSpringSet springs = drag_springs(state, 1);
        Focal_FluidMotion_to(&state->motion, values, &springs, Focal_nowMs());
    } else {
        const float values[DRAG_CHANNELS] = {raw.x, raw.y};
        Focal_FluidMotion_jump(&state->motion, values, 0, 0);
        drag_write(state, shown, list_moving ? (struct Focal_FluidDragPoint){0} : velocity);
    }
    state->pointer_target = shown;
    Focal_setNeedsPlace(Focal_Layer_index(state->sheet_id));
    return list_moving;
}

static void drag_release(struct Focal_FluidDragState *state,
    struct Focal_FluidDragPoint from, struct Focal_FluidDragPoint velocity)
{
    struct Focal_FluidDragPoint points[DRAG_SNAPS];
    const unsigned int count = drag_points(&state->props, points, DRAG_SNAPS);
    const float rate = drag_deceleration(state);
    const unsigned int previous = state->snap;
    state->tracking = 0;
    state->started = 0;
    if (count) {
        state->snap = Focal_FluidDragSnap(points, count, from, velocity, rate);
        drag_settle(state, points[state->snap], velocity, 0);
    } else {
        const struct Focal_FluidDragPoint projected = {
            from.x + Focal_FluidDragProject(velocity.x, rate),
            from.y + Focal_FluidDragProject(velocity.y, rate),
        };
        state->snap = (unsigned int)-1;
        drag_settle(state, drag_clamp(state, projected), velocity, 0);
    }
    /* Emit after setting the goal, so a caller can redirect this release. */
    const unsigned int snap = state->snap;
    state->velocity = velocity;
    if (state->props.on_end)
        state->props.on_end(state->props.context, count ? (int)snap : -1);
    if (count && snap != previous && state->snap == snap && state->props.on_snap)
        state->props.on_snap(state->props.context, snap);
    Focal_setNeedsPlace(Focal_Layer_index(state->sheet_id));
}

static int drag_pan(void *context, const struct Focal_Gesture *gesture)
{
    struct Focal_FluidDragState *state = context;
    if (!state) return 0;
    switch (gesture->phase) {
    case FOCAL_GESTURE_SHOULD_RECEIVE:
        if (state->props.disabled) return 0;
        state->in_scroll = (unsigned char)drag_in_scroll(state, gesture->start_x,
                                                         gesture->start_y);
        /* Caught on its way: it stops under the finger instead of going on
         * to its snap point, as upstream catches a moving sheet. */
        if (state->motion.moving && !state->tracking) {
            const float dx = state->goal.x - state->offset.x;
            const float dy = state->goal.y - state->offset.y;
            const float vx = state->velocity.x, vy = state->velocity.y;
            if (dx * dx + dy * dy <= 4 && vx * vx + vy * vy <= 1600) {
                drag_settle(state, state->goal, (struct Focal_FluidDragPoint){0}, 1);
                Focal_setNeedsPlace(Focal_Layer_index(state->sheet_id));
                return 1;
            }
            Focal_FluidMotion_stop(&state->motion);
            state->caught = 1;
            state->settling = 0;
            state->following = 0;
            state->velocity = (struct Focal_FluidDragPoint){0.0f, 0.0f};
            Focal_setNeedsPlace(Focal_Layer_index(state->sheet_id));
            if (state->props.on_start && !state->started) {
                state->started = 1;
                state->props.on_start(state->props.context);
            }
        }
        return 1;
    case FOCAL_GESTURE_SHOULD_BEGIN:
        return !state->props.disabled && drag_accepts(state, gesture);
    case FOCAL_GESTURE_BEGAN:
        /* Keep both positions as the origin of one continuous pull. */
        state->begin = drag_unstretch(state, state->offset);
        state->scroll_origin = 0;
        if (state->in_scroll) {
            struct Focal_ScrollMetrics metrics;
            if (Focal_ScrollView_metrics(state->props.scroll_id, &metrics)) {
                state->scroll_origin = fluid_max(0, metrics.offset);
                if (state->scroll_origin > 0)
                    state->scroll_driven = Focal_ScrollView_dragToID(state->props.scroll_id,
                        state->scroll_origin, gesture->time_ms);
            } else state->in_scroll = 0;
        }
        state->pointer_target = state->offset;
        state->caught = 0;
        state->tracking = 1;
        state->following = state->props.has_follow && state->props.follow.duration > 0;
        state->settling = 0;
        Focal_FluidMotion_stop(&state->motion);
        if (state->props.on_start && !state->started) {
            state->started = 1;
            state->props.on_start(state->props.context);
        }
        drag_follow_pointer(state, gesture);
        return 1;
    case FOCAL_GESTURE_CHANGED:
        if (!state->tracking) return 0;
        drag_follow_pointer(state, gesture);
        return 1;
    case FOCAL_GESTURE_ENDED: {
        if (!state->tracking) return 0;
        const int scrolling = drag_follow_pointer(state, gesture);
        const struct Focal_FluidDragPoint velocity = drag_velocity(state, gesture);
        const float along = state->props.axis == FOCAL_FLUID_DRAG_VERTICAL ? velocity.y : velocity.x;
        drag_finish_scroll(state, scrolling ? along : 0);
        drag_release(state, state->pointer_target, scrolling ? (struct Focal_FluidDragPoint){0} : velocity);
        return 1;
    }
    case FOCAL_GESTURE_CANCELED:
        drag_finish_scroll(state, 0);
        if (state->tracking) drag_release(state, state->offset, (struct Focal_FluidDragPoint){0});
        return 1;
    default:
        return 0;
    }
}

/* Placement puts the sheet where the drag has it and starts its motion while
 * it settles or follows. The rubber past its bounds is not a layer property
 * of the springs' values, so the owner follows them. */
static int drag_place(void *context, uint16_t layer, double now_ms)
{
    struct Focal_FluidDragState *state = context;
    (void)now_ms;
    if (!state) return 0;
    Focal_setLayerPosition(layer, state->offset.x, state->offset.y);
    if (state->caught || state->motion.moving) Focal_startMotion(layer);
    return 0;
}

static int drag_move(void *context, uint16_t layer, double now_ms)
{
    struct Focal_FluidDragState *state = context;
    struct Focal_FluidDragPoint position, velocity;
    float values[DRAG_CHANNELS];
    float speeds[DRAG_CHANNELS];
    int moving;
    if (!state) return 0;
    if (state->caught) {
        if (Focal_Touch_down()) {
            Focal_startMotionAt(layer, now_ms);
            return 1;
        }
        state->caught = state->started = 0;
        drag_settle(state, state->goal, (struct Focal_FluidDragPoint){0}, 0);
    }
    moving = Focal_FluidMotion_follow(&state->motion, now_ms);
    Focal_FluidMotion_values(&state->motion, values, DRAG_CHANNELS);
    Focal_FluidMotion_velocities(&state->motion, speeds, DRAG_CHANNELS);
    if (!state->following && !moving && !state->settling) return 0;
    position = drag_stretch(state, (struct Focal_FluidDragPoint){values[DRAG_X], values[DRAG_Y]});
    velocity = (struct Focal_FluidDragPoint){speeds[DRAG_X], speeds[DRAG_Y]};
    drag_write(state, position, velocity);
    Focal_setLayerPosition(layer, state->offset.x, state->offset.y);
    if (moving) return 1;
    /* Arriving is the rest: report it once the spring has settled. */
    if (state->settling) {
        state->settling = 0;
        state->velocity = (struct Focal_FluidDragPoint){0.0f, 0.0f};
        if (state->props.on_rest) state->props.on_rest(state->props.context);
    }
    return 0;
}

/* How far the sheet may travel on an axis: the farthest snap, or its bound,
 * plus the sheet itself so the track holds it at the end of its trip. */
static float drag_track(const struct Focal_FluidDragState *state, int axis,
                        float sheet)
{
    float low, high;
    drag_range(state, axis, &low, &high);
    if (high < 0.0f) high = 0.0f;
    if (low > 0.0f) low = 0.0f;
    return high - low + sheet;
}

static void drag_prepare(struct Focal_FluidDragState *state, uint32_t subject,
    struct Focal_FluidDragProps props)
{
    if (!props.points && !props.snaps) props.snap_count = 0;
    if (props.snap_count > DRAG_SNAPS) props.snap_count = DRAG_SNAPS;
    if (state->props.scroll_id != props.scroll_id) {
        drag_finish_scroll(state, 0);
        state->in_scroll = 0;
    }
    state->props = props;
    state->sheet_id = subject;
    state->sheet_width = props.width;
    state->sheet_height = props.height;
    Focal_FluidMotion_attach(&state->motion, subject, 0, 1);
    if (!state->motion.count) {
        if (props.snap_count) {
            state->snap = props.initial < props.snap_count ? props.initial : props.snap_count - 1;
            drag_point(&props, state->snap, &state->offset);
        } else {
            state->snap = (unsigned int)-1;
            state->offset = drag_clamp(state, (struct Focal_FluidDragPoint){0});
        }
        state->goal = state->offset;
        const float start[DRAG_CHANNELS] = {state->offset.x, state->offset.y};
        const struct Focal_FluidSpringSet springs = drag_springs(state, 0);
        Focal_FluidMotion_init(&state->motion, start, DRAG_CHANNELS, &springs,
                               DRAG_PRECISION, 0, state);
        return;
    }
    if (props.disabled && state->tracking) {
        drag_finish_scroll(state, 0);
        drag_release(state, state->offset, (struct Focal_FluidDragPoint){0});
    }
    if (state->tracking) return;
    struct Focal_FluidDragPoint target = drag_clamp(state, state->goal);
    if (!props.snap_count) state->snap = (unsigned int)-1;
    if (state->snap != (unsigned int)-1) {
        if (state->snap >= props.snap_count) state->snap = props.snap_count - 1;
        drag_point(&props, state->snap, &target);
    }
    /* The same detent follows changing bounds or dimensions. */
    if (target.x != state->goal.x || target.y != state->goal.y)
        drag_settle(state, target, state->velocity, !state->motion.moving);
}

static void drag_attach(struct Focal_FluidDragState *state, Clay_ElementId handle)
{
    Focal_own(state->sheet_id, 0, drag_move, drag_place, state);
    const uint16_t pan = Focal_Gesture_attach(handle.id, FOCAL_GESTURE_PAN,
        state->props.scroll_id ? FOCAL_GESTURE_ANCESTOR_PAN_FIRST : 0, drag_pan, state);
    Focal_Gesture_panSlop(pan, FOCAL_FLUID_DRAG_TOUCH_SLOP, FOCAL_FLUID_DRAG_SLOP);
}

struct Focal_FluidDragState *Focal_FluidDrag_attach(Clay_ElementId subject,
    Clay_ElementId handle, struct Focal_FluidDragProps props)
{
    struct Focal_FluidDragState *state = 0;
    FOCAL_COMPONENT(FluidDragAttachment) FOCAL_KEYED(subject.id) {
        state = FOCAL_STATE(struct Focal_FluidDragState);
        if (!state) return 0;
        drag_prepare(state, subject.id, props);
        drag_attach(state, handle);
    }
    return state;
}

void Focal_FluidDrag(struct Focal_FluidDragProps props)
{
    FOCAL_COMPONENT(FluidDrag) {
        struct Focal_FluidDragState *state = FOCAL_STATE(struct Focal_FluidDragState);
        const Clay_ElementId root_id = FOCAL_ID("drag");
        const Clay_ElementId sheet_id = FOCAL_ID("sheet");
        const Clay_ElementId handle_id = FOCAL_ID("handle");
        const unsigned short height = props.height ? props.height : 56;
        const unsigned short radius = props.radius ? props.radius : height / 2;
        const unsigned short handle = props.handle_height;
        const Clay_Color sheet = props.sheet.a ? props.sheet :
            (Clay_Color){240, 242, 247, 255};
        const Clay_Color text = props.text.a ? props.text :
            (Clay_Color){24, 26, 30, 255};
        const Clay_Color grabber = props.grabber.a ? props.grabber :
            Focal_Fluid_withAlpha(text, 0.3f);
        const float sheet_width = props.width ? (float)props.width : 180.0f;
        const float sheet_height = (float)height;
        if (!state) return;
        props.width = (unsigned short)sheet_width;
        props.height = height;
        drag_prepare(state, sheet_id.id, props);
        state->root_id = root_id.id;
        /* The track is as wide and tall as the sheet's travel plus the
         * sheet, so a sheet at its last snap still fits inside it. */
        FOCAL_LAYER(root_id,
            .layout = {
                .sizing = {CLAY_SIZING_FIXED(drag_track(state, 0, sheet_width)),
                           CLAY_SIZING_FIXED(drag_track(state, 1, sheet_height))},
            },
            .clip = {.horizontal = true, .vertical = true}) {
            FOCAL_LAYER(sheet_id,
                .layout = {
                    .sizing = {CLAY_SIZING_FIXED(sheet_width),
                               CLAY_SIZING_FIXED(sheet_height)},
                    .layoutDirection = CLAY_TOP_TO_BOTTOM,
                    .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                       .y = CLAY_ALIGN_Y_CENTER},
                },
                .backgroundColor = sheet,
                .cornerRadius = CLAY_CORNER_RADIUS(radius),
                .interactive = handle == 0) {
                if (handle) {
                    FOCAL_LAYER(handle_id,
                        .layout = {
                            .sizing = {CLAY_SIZING_GROW(0),
                                       CLAY_SIZING_FIXED(handle)},
                            .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                               .y = CLAY_ALIGN_Y_CENTER},
                        },
                        .interactive = true) {
                        CLAY(FOCAL_ID("grabber"), {
                            .layout = {.sizing = {CLAY_SIZING_FIXED(36),
                                                  CLAY_SIZING_FIXED(5)}},
                            .backgroundColor = grabber,
                            .cornerRadius = CLAY_CORNER_RADIUS(3),
                        }) {}
                    }
                }
                Clay_String title = Focal_Fluid_text(props.title);
                CLAY(FOCAL_ID("title"), {
                    .layout = {
                        .sizing = {CLAY_SIZING_GROW(0),
                                   handle ? CLAY_SIZING_GROW(0) : CLAY_SIZING_FIT(0)},
                        .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                           .y = CLAY_ALIGN_Y_CENTER},
                    },
                }) {
                    if (title.length) CLAY_TEXT(title, CLAY_TEXT_CONFIG({
                        .fontSize = 16, .textColor = text,
                        .wrapMode = CLAY_TEXT_WRAP_NONE}));
                }
            }
        }
        drag_attach(state, handle ? handle_id : sheet_id);
    }
}

#if FOCAL_PREVIEWS
#include "../preview/fluid_preview.h"

FOCAL_PREVIEW("A sheet dragged between its snap points", .component = "Fluid Drag",
              .description = "Drag the sheet sideways and let go: it springs onto the nearest of three stops.",
              .height = 260) {
    static const int snaps[] = {0, 150, 300};
    (void)props;
    FOCAL_FLUID_PREVIEW_PAGE(.padding = {60, 60, 40, 40},
                             .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                                .y = CLAY_ALIGN_Y_CENTER}) {
        CLAY(FOCAL_ID("stage"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(520), CLAY_SIZING_FIXED(160)},
                       .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                          .y = CLAY_ALIGN_Y_CENTER}},
            .backgroundColor = {18, 19, 22, 255},
            .cornerRadius = CLAY_CORNER_RADIUS(22),
        }) {
            FOCAL_FLUID_DRAG("sheet", .snaps = snaps, .snap_count = 3, .initial = 1,
                .axis = FOCAL_FLUID_DRAG_HORIZONTAL,
                .width = 180, .height = 64, .radius = 32, .title = "Drag me",
                .sheet = {236, 238, 244, 255}, .text = {22, 24, 28, 255});
        }
    }
}

FOCAL_PREVIEW("A card dragged by its grabber", .component = "Fluid Drag",
              .description = "Only the grabber moves the card: drag it down and it springs back to a stop.",
              .height = 400) {
    static const int snaps[] = {0, 84, 168};
    (void)props;
    FOCAL_FLUID_PREVIEW_PAGE(.padding = {40, 40, 30, 30},
                             .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                                .y = CLAY_ALIGN_Y_CENTER}) {
        CLAY(FOCAL_ID("stage"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(320), CLAY_SIZING_FIXED(290)},
                       .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                          .y = CLAY_ALIGN_Y_CENTER}},
            .backgroundColor = {18, 19, 22, 255},
            .cornerRadius = CLAY_CORNER_RADIUS(22),
            .clip = {.horizontal = true, .vertical = true},
        }) {
            FOCAL_FLUID_DRAG("card", .snaps = snaps, .snap_count = 3, .initial = 0,
                .axis = FOCAL_FLUID_DRAG_VERTICAL,
                .width = 280, .height = 100, .radius = 24, .handle_height = 34,
                .title = "Nearby", .sheet = {236, 238, 244, 255},
                .text = {22, 24, 28, 255}, .grabber = {120, 124, 132, 255});
        }
    }
}
#endif

