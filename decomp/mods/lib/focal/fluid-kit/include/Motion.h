#ifndef FOCAL_FLUID_MOTION_H
#define FOCAL_FLUID_MOTION_H

#include <stdint.h>
#include "Spring.h"

/* Multi-channel spring motion from Fluid Kit's `springAnimator.ts` and
 * `motion.ts` (MIT, Copyright (c) 2026 Mikhail Mogilnikov).
 *
 * A motion is a group of animations on Focal's animation table
 * (../../MOTION.md): one per channel that is away from its goal, each on
 * Focal's bouncing spring (Focal_Curve_springBounce) and at rest together.
 * The draw advances them at every presented frame. The motion holds each
 * channel's goal and the value its owner last read, and integrates nothing.
 *
 * A motion's animations belong to an owned layer (Focal_own), on consecutive
 * channels of it (Focal_FluidMotion_attach). Its calls are valid wherever
 * Focal_animate is. A target asked for before that layer exists is flown
 * once it does. */

/* Transition endpoint values. A clear `has_` flag leaves that property
 * unchanged; opacity is normalized, scale is a multiplier, and x/y/blur use
 * layout pixels. */
struct Focal_FluidTransition {
    float opacity, scale, blur, x, y;
    unsigned char has_opacity, has_scale, has_blur, has_x, has_y;
};

/* Defaults for transition constructors. */
#define FOCAL_FLUID_TRANSITION_DEFAULT_SCALE 0.96f
#define FOCAL_FLUID_TRANSITION_DEFAULT_BLUR 8.0f
#define FOCAL_FLUID_TRANSITION_DEFAULT_BLUR_SCALE 0.9f
#define FOCAL_FLUID_TRANSITION_DEFAULT_MOVE_Y 12.0f

/* Construct common opacity, scale, blur-replacement, and move transitions. */
struct Focal_FluidTransition Focal_FluidTransition_opacity(void);
struct Focal_FluidTransition Focal_FluidTransition_scale(float scale);
struct Focal_FluidTransition Focal_FluidTransition_blurReplace(float blur,
                                                               float scale);
struct Focal_FluidTransition Focal_FluidTransition_move(float x, float y);

#define FOCAL_FLUID_MOTION_CHANNELS 8u

/* One shared spring, or an individual spring for each channel. */
struct Focal_FluidSpringSet {
    struct Focal_FluidSpring shared;
    struct Focal_FluidSpring channel[FOCAL_FLUID_MOTION_CHANNELS];
    unsigned char per_channel;
};

/* One channel's position, velocity, and goal use caller-defined units;
 * velocity is per second. `precision` is the rest threshold in position
 * units. The position and velocity are the ones last read
 * (Focal_FluidMotion_follow) or set. */
struct Focal_FluidMotionChannel {
    float position, velocity, goal, precision;
    unsigned char flying;  /* the table holds its animation */
    unsigned char request; /* what its next flight carries, and whether one is wanted */
};

typedef void (*Focal_FluidMotionRest)(void *context);

/* A multi-channel spring. The caller owns it, like every value here, and
 * zeroes it before its first use. */
struct Focal_FluidMotion {
    struct Focal_FluidMotionChannel channels[FOCAL_FLUID_MOTION_CHANNELS];
    struct Focal_FluidSpringSet springs;
    Focal_FluidMotionRest on_rest;
    void *context;
    double start_ms;        /* when the target under way was asked for */
    double request_ms;      /* when a target was last asked for */
    uint32_t layer;         /* the owned layer its animations belong to */
    unsigned char first;    /* its first animation channel on that layer */
    unsigned char followed; /* its owner runs every frame while it moves */
    unsigned char group;    /* the table group its animations rest in; 0 with none */
    unsigned char count;
    unsigned char moving;   /* a target was asked for and its rest is not heard yet */
};

/* Set the global animation time scale (default 1). It scales the springs of
 * flights asked for from then on, not the draw's step. While it is 0 no
 * flight starts. */
void Focal_FluidMotion_setTimeScale(float scale);
/* Scale the longest step a late frame may take (a thirtieth of a second) for
 * a scaled logical clock, for flights asked for from then on. */
void Focal_FluidMotion_setClockRate(float rate);

/* Fly on the owned layer with element id `layer_id`, on its animation
 * channels `first_channel` up to `first_channel + count - 1`. `followed`:
 * the owner's `move` runs on every presented frame while the motion moves
 * (FOCAL_FLIGHT_FOLLOWED), for what its values drive that is not a bound
 * layer property. The attachment survives Focal_FluidMotion_init. */
void Focal_FluidMotion_attach(struct Focal_FluidMotion *motion, uint32_t layer_id,
                              unsigned int first_channel, int followed);

/* Initialize from `count` values (1..8), at rest on them, copying values and
 * springs into the state. Return nonzero for invalid arguments. A flight
 * under way ends. `on_rest` and `context` are retained until
 * reinitialization; the caller owns the context. */
int Focal_FluidMotion_init(struct Focal_FluidMotion *motion,
                           const float *values, unsigned int count,
                           const struct Focal_FluidSpringSet *springs,
                           float precision,
                           Focal_FluidMotionRest on_rest, void *context);
/* Give up its animations; it is uninitialized again and keeps its
 * attachment. */
void Focal_FluidMotion_release(struct Focal_FluidMotion *motion);

/* Set the rest threshold for one channel, for flights asked for from then
 * on. */
void Focal_FluidMotion_setPrecision(struct Focal_FluidMotion *motion,
                                    unsigned int channel, float precision);

/* Copy up to `capacity` channel values or velocities to `out`; return the
 * number written. `out` is caller-owned. */
unsigned int Focal_FluidMotion_values(const struct Focal_FluidMotion *motion,
                                      float *out, unsigned int capacity);
unsigned int Focal_FluidMotion_velocities(const struct Focal_FluidMotion *motion,
                                          float *out, unsigned int capacity);

/* Start a flight toward `target`, asked for at `now_ms`. Target contains
 * `count` floats. Each channel keeps the value and velocity the draw has; a
 * non-null spring set replaces the current set. A channel at rest on its
 * target takes no animation. */
void Focal_FluidMotion_to(struct Focal_FluidMotion *motion,
                          const float *target,
                          const struct Focal_FluidSpringSet *springs,
                          double now_ms);
/* Set one channel's velocity, in the channel's units per second. */
void Focal_FluidMotion_setVelocity(struct Focal_FluidMotion *motion,
                                   unsigned int channel, float velocity);
/* Change the goal without restarting the current flight
 * (FOCAL_FLIGHT_CONTINUE). `target` contains `count` floats. */
void Focal_FluidMotion_retarget(struct Focal_FluidMotion *motion,
                                const float *target, double now_ms);
/* Set selected channel positions without changing goals: a flight under way
 * goes on from them. `values` and non-null `which` contain `count` entries;
 * null `which` selects all. Null `velocity` preserves current velocities. */
void Focal_FluidMotion_jump(struct Focal_FluidMotion *motion,
                            const float *values, const unsigned char *which,
                            const float *velocity);
/* Put selected channels at rest on `values`: their position and goal, with
 * no velocity. Their flights end. */
void Focal_FluidMotion_rest(struct Focal_FluidMotion *motion,
                            const float *values, const unsigned char *which);
/* Stop at the positions last read. What its bindings drove goes back to the
 * values its layers hold. */
void Focal_FluidMotion_stop(struct Focal_FluidMotion *motion);

/* Read each channel as the frame presented at `at_ms` will show it
 * (Focal_animationValueAt), after asking for any flight that could not start
 * before. The owner calls it from its `move` or placement with the time it
 * is given, or from the layout of the frame being prepared. Return nonzero
 * while moving. When its animations are reported finished it is on its
 * goals, and `on_rest` runs once. */
int Focal_FluidMotion_follow(struct Focal_FluidMotion *motion, double at_ms);

/* Drive a property (enum Focal_AnimatedProperty) of the layer with element
 * id `target_layer` from one channel's flight:
 * clamp(offset + scale * value, minimum, maximum), minimum > maximum for no
 * clamp. The caller sets the layer's own property to where the flight ends.
 * Return 0, or -1 while the channel has no flight: the caller then sets the
 * property from the channel's value itself. The binding goes with the
 * flight. */
int Focal_FluidMotion_bind(const struct Focal_FluidMotion *motion, unsigned int channel,
                           uint32_t target_layer, unsigned int property,
                           float offset, float scale, float minimum, float maximum);

/* Return the spring assigned to a channel. */
struct Focal_FluidSpring Focal_FluidMotion_springOf(
    const struct Focal_FluidMotion *motion, unsigned int channel);

#endif
