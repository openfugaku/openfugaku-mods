#ifndef FOCAL_DIAL_MOTION_H
#define FOCAL_DIAL_MOTION_H

/* The motion the dial and the choice strip share, in steps. A sideways drag
 * moves the position with the finger, one to one, and a third as much past
 * either end; the held step moves only once the position is 0.7 of a step
 * past it, so a finger resting on a boundary does not flicker. Let go fast
 * and it coasts, losing 6% of its speed every 16 ms, then settles on the held
 * step with a cubic ease-out. A glide settles onto a value set from elsewhere
 * and chooses nothing on the way.
 *
 * This is policy: the coast and the settle are flights of the position on
 * the toolkit's animation table (../MOTION.md, the dial row). A call that
 * starts one leaves it in `flight` with `requested` set; the owner takes it
 * (Focal__DialMotion_takeFlight) and flies it. The owner hands what the table
 * shows back to Focal__DialMotion_shown, which moves the held step and,
 * when a coast ends, asks for the settle. */

#include "focal_animation_table.h"

#include <stdint.h>

enum { FOCAL_DIAL_IDLE, FOCAL_DIAL_DRAGGING, FOCAL_DIAL_COASTING, FOCAL_DIAL_SETTLING };

struct Focal__DialMotion {
    float position;      /* steps; step 0 at 0; as last shown */
    float velocity;      /* steps per second, as last shown */
    float drag_start;
    float target;        /* where the flight asked for ends */
    struct Focal_Flight flight;
    int16_t held;
    uint16_t count;
    uint16_t settle_ms;  /* 0: 200 ms */
    uint8_t phase, gliding, requested;
};

/* At rest on `step` of `count`. */
void Focal__DialMotion_rest(struct Focal__DialMotion *motion, unsigned int step,
                            unsigned int count);
/* A finger down: a coast, settle or glide stops at `shown`, where the owner
 * stopped its flight. */
void Focal__DialMotion_grab(struct Focal__DialMotion *motion, float shown);
/* The drag begins from where the dial shows. */
void Focal__DialMotion_beginDrag(struct Focal__DialMotion *motion);
/* The finger has moved `translation` pixels since the drag began. */
void Focal__DialMotion_drag(struct Focal__DialMotion *motion, float translation,
                            float spacing);
/* The finger lifts moving `velocity` pixels per second. */
void Focal__DialMotion_release(struct Focal__DialMotion *motion, float velocity,
                               float spacing, double now);
/* Settle onto the held step from where the dial shows; `moving` when a
 * flight of the position is under way, which the settle takes over. */
void Focal__DialMotion_settle(struct Focal__DialMotion *motion, double now, int moving);
/* Slide to `step`, choosing nothing on the way. */
void Focal__DialMotion_glide(struct Focal__DialMotion *motion, unsigned int step,
                             double now, int moving);
/* Moves the flight asked for into `out`: 1 when there was one. */
int Focal__DialMotion_takeFlight(struct Focal__DialMotion *motion, struct Focal_Flight *out);
/* The table refused the flight taken: at rest where it would have ended. */
void Focal__DialMotion_refused(struct Focal__DialMotion *motion);
/* The position as the table shows it (null: no record). A coast that came
 * to rest asks for the settle. Nonzero while the dial moves. */
int Focal__DialMotion_shown(struct Focal__DialMotion *motion,
                            const struct Focal_AnimationValue *value);
/* The held step, within the scale. */
unsigned int Focal__DialMotion_step(const struct Focal__DialMotion *motion);

#endif
