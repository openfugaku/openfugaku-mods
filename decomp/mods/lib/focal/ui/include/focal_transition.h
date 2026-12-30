#ifndef FOCAL_TRANSITION_H
#define FOCAL_TRANSITION_H

/* Transition motion: one
 * horizontal offset between open (0) and closed (`closed`, pixels to the
 * right), moved by a record of the toolkit's animation table or followed by
 * a finger, and the layer values a push or presentation derives from it
 * (../../MOTION.md, the ui/transition.c row). Motion sets layer properties
 * only. The numbers are those measured from UIKit: the 500 ms navigation
 * position spring, gesture releases timed from their speed, and
 * presentation-time sampling of a tracked finger. Nothing here knows about
 * menus. */

#include <stdint.h>
#include "../../layer/include/focal_layer_tree.h"
#include "focal_gesture.h"
#include "../../motion/include/focal_animation_table.h"

struct Focal_UI;

enum Focal_TransitionTiming {
    FOCAL_TRANSITION_POPOVER,         /* a themed duration: omega 10000 / ms */
    FOCAL_TRANSITION_NAVIGATION,      /* UINavigationController's 500 ms */
    FOCAL_TRANSITION_GESTURE_RELEASE, /* duration from the release speed */
    FOCAL_TRANSITION_CUBIC_BEZIER,
};

/* The standard kinds tools observe from a push transition. */
enum Focal_PushKind { FOCAL_PUSH_POPUP, FOCAL_PUSH_WINDOW, FOCAL_PUSH_PAGE };

struct Focal_Transition {
    /* 0 open, `closed` closed. While a flight moves it, where the flight
     * ends: the model's value. */
    float offset;
    float start;       /* where the current motion began */
    float target;
    float velocity;    /* pixels per second */
    float closed;      /* the closed offset; progress is measured against it */
    float elapsed_ms;  /* of the flight, as the last commit saw it */
    float duration_ms;
    float omega;
    /* Time zero of the next flight: a release's gesture time, or a start
     * without waiting for the frame showing it; 0 starts at that frame. */
    double begin_ms;
    float bezier_x1, bezier_y1, bezier_x2, bezier_y2;
    /* Finger tracking: the latest offset, and the offsets of the input
     * reports with their delivery times for presentation-time sampling. The
     * finger's travel counts from `drag_base`, where it took the transition. */
    float drag_offset, drag_base;
    struct Focal_Tracker presented;
    /* Release velocity estimate in closed distances per second (and its
     * acceleration), over the last three samples on the input clock. */
    float drag_velocity, drag_acceleration;
    float drag_average_velocity, drag_average_acceleration;
    float drag_velocities[3], drag_accelerations[3];
    unsigned int drag_time, drag_query_time, drag_samples, drag_input;
    float release_delay_ms;
    unsigned char drag_changed;
    unsigned char timing; /* enum Focal_TransitionTiming */
    unsigned char initialized;
    unsigned char target_open;
    unsigned char moving;
    unsigned char dragging;
    unsigned char flight; /* a target set since the owner's last step */
    unsigned char flying; /* the owner's record holds a flight */
    unsigned char placed; /* placed without motion since: the next flight starts there */
    unsigned char followed; /* its owner also runs at each frame while it flies */
};

/* Aim at open (nonzero) or closed with the popover clock of `duration_ms`.
 * The first call after zeroing (or clearing `initialized`) places the offset
 * at the target without motion. Return nonzero when a motion started. */
int Focal_Transition_setTarget(struct Focal_Transition *transition, int open,
                                 float closed, unsigned int duration_ms);
int Focal_Transition_setBezierTarget(struct Focal_Transition *transition, int open,
                                      float closed, unsigned int duration_ms,
                                      float x1, float y1, float x2, float y2);
/* The same with UINavigationController's 500 ms position spring. */
int Focal_Transition_setNavigationTarget(struct Focal_Transition *transition,
                                            int open, float closed);
/* The flight that takes the offset to its target as its timing says: the
 * navigation and popover springs and a bezier start at the frame showing
 * them, a release at the gesture's time. A first flight (`fresh`) starts
 * from the offset; a later one continues from where the draw has it. */
struct Focal_Flight Focal_Transition_flight(const struct Focal_Transition *transition, int fresh);
/* The owner's step for its transition on animation `channel` of `owner`:
 * while a finger drags, show the tracked offset at `now_ms`; after a new
 * target, request its flight; otherwise read the flight back (`moving`,
 * `elapsed_ms`; at rest the offset is the target and the record is
 * removed). Return nonzero while a finger drags. The owner runs when a
 * report arrives and at Focal_Transition_due; otherwise only when its
 * flight ends. */
/* While a finger drags and a report it has not shown is too new to show:
 * return 1 and write the frame-clock time it may be shown, when the owner
 * runs again (Focal_startMotionAt). */
int Focal_Transition_due(const struct Focal_Transition *transition, double *at_ms);
int Focal_Transition_step(struct Focal_Transition *transition, uint16_t owner,
                          unsigned int channel, double now_ms);
/* A finger takes the transition on animation `channel` of `owner`, in motion
 * or at rest: it stops where the draw shows it, and the drag that follows
 * moves it from there. */
void Focal_Transition_catch(struct Focal_Transition *transition, uint16_t owner,
                            unsigned int channel);
/* Follow a finger that moved `offset` since it took the transition (which
 * stops at 0) with `velocity` (pixels per second), reported at `input_counts` on the 3 MHz input clock and delivered
 * at `delivery_ms`. */
void Focal_Transition_drag(struct Focal_Transition *transition, float offset,
                            float velocity, unsigned int input_counts,
                            double delivery_ms);
/* Show the tracked offsets whose reports are at least 2 ms old at `now_ms`. */
void Focal_Transition_present(struct Focal_Transition *transition, double now_ms);
/* At the finger's lift, sample what the handoff snapshot shows. */
void Focal_Transition_finishTracking(struct Focal_Transition *transition,
                                       double delivery_ms);
/* Whether a release with `velocity` at `input_counts` completes the
 * dismissal (projects past the threshold). */
int Focal_Transition_releaseDecision(struct Focal_Transition *transition,
                                       float velocity, unsigned int input_counts);
/* Hand the finger's offset to the release spring toward open or closed,
 * from the gesture's time `at_ms`. */
void Focal_Transition_release(struct Focal_Transition *transition, int open,
                               float velocity, double at_ms);

enum Focal_TransitionPan {
    FOCAL_TRANSITION_TRACKING,
    FOCAL_TRANSITION_RETURNING, /* released: springs back open */
    FOCAL_TRANSITION_CLOSING,   /* released past the decision: springs closed */
};
/* Follow a horizontal pan that drags toward closed: BEGAN, CHANGED and
 * ENDED track each report since the previous call (a lift at the last
 * movement's time); ENDED then releases with the gesture's velocity, toward
 * closed when the release decision completes it, and CANCELED springs back
 * open. A release before anything was tracked changes nothing and returns
 * RETURNING. Return enum Focal_TransitionPan. */
int Focal_TransitionPan(struct Focal_Transition *transition,
                          const struct Focal_Gesture *gesture);

/* The back and dismiss pans' rules: an edge pan receives in its corridor,
 * a horizontal pan only outside it; a horizontal pan begins for mostly
 * horizontal movement. */
int Focal_TransitionPan_receives(const struct Focal_Gesture *gesture);
int Focal_TransitionPan_begins(const struct Focal_Gesture *gesture);

/* 1 open, 0 closed. With no distance to move (an alert in place), the
 * progress is where it is headed. */
static inline float Focal_Transition_progress(const struct Focal_Transition *transition)
{
    if (transition->closed != 0.0f) return 1.0f - transition->offset / transition->closed;
    return transition->target_open ? 1.0f : 0.0f;
}

/* ---- Push values ------------------------------------------------------- */

/* What a push or presentation does to the layers at full progress: the
 * scrim's opacity, and the underneath layer's scale and drop (a fraction of
 * the screen's height; a sheet over a page). */
struct Focal_PushStyle {
    float scrim_opacity, underneath_scale, underneath_drop;
    float underneath_parallax; /* pixels left at full presentation */
};

/* Layer values for one progress (0 dismissed, 1 presented). */
struct Focal_PushValues {
    float front_x, underneath_x, underneath_y, underneath_scale, scrim;
};

/* The layers values apply to; FOCAL_LAYER_NONE for absent ones. The scrim is
 * a black layer between the two whose opacity follows, or, with
 * `scrim_dims`, an opaque layer that is darkened as such a layer would
 * darken it (Focal_Layer_setDim), with no pixel blended. */
struct Focal_PushLayers {
    uint16_t underneath, front, shadow, scrim;
    uint8_t scrim_dims;
};

/* What tools read of a transition, written with a sequence that is odd
 * while it changes. `kind` is the caller's. A navigation stack and a
 * presentation each keep one in the toolkit's record for their element id;
 * Focal_PushState_at reads it. */
struct Focal_PushState {
    unsigned int sequence, kind, moving;
    float progress;
    struct Focal_PushValues values;
};

struct Focal_PushValues Focal_PushValues(const struct Focal_PushStyle *style,
                                             float progress, float closed_distance,
                                             float height);
/* Set the layers' positions, the underneath layer's scale about the screen's
 * center (the tree's root layer) and the scrim's opacity or
 * the dim that stands for it. */
void Focal_pushApply(struct Focal_LayerTree *tree, const struct Focal_PushLayers *layers,
                       const struct Focal_PushValues *values);
/* Bind the layers to the offset on animation `channel` of `owner`, so that
 * the draw gives them Focal_PushValues of the offset it shows. */
void Focal_pushBind(uint16_t owner, unsigned int channel, const struct Focal_LayerTree *tree,
                    const struct Focal_PushLayers *layers, const struct Focal_PushStyle *style,
                    float closed_distance, float height);
/* Publish `values` with the layers' applied properties. */
void Focal_pushObserve(struct Focal_PushState *out,
                         const struct Focal_LayerTree *tree,
                         const struct Focal_PushLayers *layers, unsigned int kind,
                         int moving, float progress,
                         const struct Focal_PushValues *values);

/* The push state recorded under element id `id` (a navigation container's
 * or a presentation's), while that mechanism is declared; 0 otherwise. */
const struct Focal_PushState *Focal_PushState_at(uint32_t id);

#endif
