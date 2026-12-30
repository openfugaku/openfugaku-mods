#ifndef FOCAL_FLUID_DRAG_H
#define FOCAL_FLUID_DRAG_H

#include "clay.h"
#include "Motion.h"

/* Drag, from Fluid Kit's `drag/index.ts` (MIT, Copyright (c) 2026 Mikhail
 * Mogilnikov): one element moved by a pointer, along one axis or both,
 * following the finger exactly and pulling back like rubber past its bounds.
 * Let go, it heads for the nearest snap point on a spring that keeps the
 * release's speed. With a `follow` spring it chases the pointer. Drag
 * recognition uses the axis-specific slop constants below.
 *
 * Supply snap offsets in pixels along the selected axis. `initial` and
 * the index reported by `on_snap` refer to positions in the snap array.
 * Offsets are pixels and velocities are pixels per second. Release velocity
 * projects the destination and is preserved by the settling spring.
 *
 *   static const int stops[] = {0, 84, 168};
 *   FOCAL_FLUID_DRAG("sheet", .axis = FOCAL_FLUID_DRAG_VERTICAL,
 *       .snaps = stops, .snap_count = 3, .initial = 1,
 *       .width = 280, .height = 100, .handle_height = 34,
 *       .title = "Nearby", .sheet = {236, 238, 244, 255},
 *       .text = {22, 24, 28, 255});
 *
 * Use `points` for a two-axis drag. Compose a sheet and a Focal ScrollView
 * with `Focal_FluidDrag_attach` for continuous handoff on one axis. */

enum Focal_FluidDragAxis {
    FOCAL_FLUID_DRAG_BOTH,
    FOCAL_FLUID_DRAG_HORIZONTAL,
    FOCAL_FLUID_DRAG_VERTICAL,
};

struct Focal_FluidDragPoint {
    float x, y;
};

/* Release and edge behavior. A zero-duration spring uses the default.
 * A zero rubberband stops at the edge. A zero deceleration releases in place. */
struct Focal_FluidDragPhysics {
    struct Focal_FluidSpring spring;
    float rubberband, deceleration;
};

/* Offset bounds in pixels. Equal endpoints derive the range from snap points. */
struct Focal_FluidDragBounds {
    float low_x, high_x, low_y, high_y;
};

/* Rubberband coefficient beyond bounds; zero clamps at the bound. */
#define FOCAL_FLUID_DRAG_RUBBERBAND 0.55f
/* Per-millisecond velocity multiplier used to project release distance. */
#define FOCAL_FLUID_DRAG_DECELERATION 0.998f
/* A drag starts after the pointer has moved this far along its axis. */
#define FOCAL_FLUID_DRAG_SLOP 4.0f
#define FOCAL_FLUID_DRAG_TOUCH_SLOP 8.0f

/* Return the default settling spring. */
struct Focal_FluidSpring Focal_FluidDragSpring(void);

/* Convert between overshoot and displayed rubberband distance, in pixels. */
float Focal_FluidDragBand(float over, float size, float coefficient);
float Focal_FluidDragUnband(float shown, float size, float coefficient);

/* How far a release at this velocity coasts before coming to rest. */
float Focal_FluidDragProject(float velocity, float deceleration);

struct Focal_FluidDragHandoff {
    float sheet, scroll;
};

/* Split a pull between sheet position and scroll offset, in pixels. */
struct Focal_FluidDragHandoff Focal_FluidDragHandoff(float sheet, float open,
                                                   float initial_scroll);

/* Return the point nearest the projected resting position. Positions are in
 * pixels, velocities in pixels per second, and deceleration per millisecond. */
unsigned int Focal_FluidDragSnap(const struct Focal_FluidDragPoint *points,
                                 unsigned int count,
                                 struct Focal_FluidDragPoint position,
                                 struct Focal_FluidDragPoint velocity, float deceleration);

/* What moves: a sheet in a track. Snaps are offsets along the axis it moves
 * on; `points` gives x/y offsets for `FOCAL_FLUID_DRAG_BOTH` and takes
 * precedence over `snaps`. A zero `handle_height` uses the full sheet; a
 * nonzero value selects a top strip, in pixels. Arrays, strings, and a
 * non-null `physics` value must remain valid while the component is active. */
struct Focal_FluidDragProps {
    const int *snaps;
    const struct Focal_FluidDragPoint *points;
    unsigned int snap_count, initial;
    struct Focal_FluidDragBounds bounds;
    unsigned short width, height, radius, handle_height;
    Clay_Color sheet, text, grabber;
    const char *title;
    unsigned char axis;          /* enum Focal_FluidDragAxis */
    /* Null: default settling spring, rubber band, and deceleration. */
    const struct Focal_FluidDragPhysics *physics;
    /* Not dragged while set: a drag under way settles where it is. */
    unsigned char disabled;
    /* Chase the pointer with this spring while dragging. */
    unsigned char has_follow;
    struct Focal_FluidSpring follow;
    /* ID of a custom scroll view inside the subject, on the same axis.
     * Pan input that starts there opens the sheet before it scrolls content. */
    uint32_t scroll_id;
    /* A pointer has it: it went down on a sheet on its way, or the drag
     * began. */
    void (*on_start)(void *context);
    void (*on_snap)(void *context, unsigned int index);
    /* Its offset and speed (px/s) whenever it moves: dragged, settling, or
     * put at a snap point. */
    void (*on_move)(void *context, struct Focal_FluidDragPoint position,
                    struct Focal_FluidDragPoint velocity);
    /* Let go, with the snap point it heads for, or -1 with none. */
    void (*on_end)(void *context, int index);
    /* Come to rest. */
    void (*on_rest)(void *context);
    void *context;
};

/* The state of one drag. */
struct Focal_FluidDragState {
    struct Focal_FluidDragProps props;
    struct Focal_FluidMotion motion;  /* x, y: settling and following */
    struct Focal_FluidDragPoint offset, velocity, begin, pointer_target, goal;
    /* Where the list was when the pan began, for continuous handoff. */
    float scroll_origin;
    unsigned char in_scroll, scroll_driven;
    unsigned int snap;
    unsigned char tracking, settling, following, started, caught;
    uint32_t root_id;                 /* the track */
    uint32_t sheet_id;                /* what moves */
    float sheet_width, sheet_height;  /* how far its rubber can stretch */
};

/* Move it to snap point `index` on its spring, or there at once. */
void Focal_FluidDrag_to(struct Focal_FluidDragState *state, unsigned int index,
                        int instant);
/* Move it to an offset within its bounds, on its spring or at once. It is no
 * longer at a snap point afterwards. */
void Focal_FluidDrag_at(struct Focal_FluidDragState *state,
                        struct Focal_FluidDragPoint target, int instant);

/* Attach drag input from `handle` to `subject`. IDs may be equal. Call during
 * the layout pass that declares both elements; the returned state is owned by
 * the component. */
struct Focal_FluidDragState *Focal_FluidDrag_attach(Clay_ElementId subject,
    Clay_ElementId handle, struct Focal_FluidDragProps props);

void Focal_FluidDrag(struct Focal_FluidDragProps props);
#define FOCAL_FLUID_DRAG(name, ...) \
    FOCAL_KEYED(name) Focal_FluidDrag((struct Focal_FluidDragProps){__VA_ARGS__})

#endif

