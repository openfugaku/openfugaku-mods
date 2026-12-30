/* Fluid Kit's multi-channel spring animator and transition values. The
 * contract is in include/Motion.h. Ported from springAnimator.ts and
 * motion.ts (MIT, Copyright (c) 2026 Mikhail Mogilnikov).
 *
 * Upstream integrates its springs in an animation frame callback. Here each
 * channel is an animation on Focal's table (../../MOTION.md): a request sets
 * a goal and asks the table for a flight, the draw advances it, and the
 * owner reads the value of the frame it prepares. */
#include "Motion.h"

#include "focal_ui.h"

/* A late frame must not step too far: upstream caps it at a thirtieth of a
 * second. */
#define MOTION_MAX_STEP_MS (1000.0f / 30.0f)

/* What a channel's next flight carries. */
enum {
    WANTS_FLIGHT = 1 << 0,   /* a flight is wanted */
    WANTS_VALUE = 1 << 1,    /* from the channel's position, not where the draw has it */
    WANTS_VELOCITY = 1 << 2, /* with the channel's velocity, not the one the draw has */
    WANTS_CONTINUE = 1 << 3, /* a new goal for the flight under way */
};

static float motion_time_scale = 1.0f;
static float motion_clock_rate = 1.0f;

static float motion_clamp(float v, float lo, float hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

void Focal_FluidMotion_setTimeScale(float scale)
{
    motion_time_scale = scale > 0.0f ? scale : 0.0f;
}

void Focal_FluidMotion_setClockRate(float rate)
{
    motion_clock_rate = rate > 0.0f ? rate : 0.0f;
}

struct Focal_FluidTransition Focal_FluidTransition_opacity(void)
{
    struct Focal_FluidTransition transition = {0};
    transition.has_opacity = 1;
    return transition;
}

struct Focal_FluidTransition Focal_FluidTransition_scale(float scale)
{
    struct Focal_FluidTransition transition = Focal_FluidTransition_opacity();
    transition.scale = scale;
    transition.has_scale = 1;
    return transition;
}

struct Focal_FluidTransition Focal_FluidTransition_blurReplace(float blur,
                                                               float scale)
{
    struct Focal_FluidTransition transition = Focal_FluidTransition_scale(scale);
    transition.blur = blur;
    transition.has_blur = 1;
    return transition;
}

struct Focal_FluidTransition Focal_FluidTransition_move(float x, float y)
{
    struct Focal_FluidTransition transition = Focal_FluidTransition_opacity();
    transition.x = x;
    transition.y = y;
    transition.has_x = 1;
    transition.has_y = 1;
    return transition;
}

/* The slot of the layer the motion's animations belong to, or
 * FOCAL_LAYER_NONE outside the toolkit or before the layer exists. */
static uint16_t motion_layer(const struct Focal_FluidMotion *motion)
{
    if (!motion->layer || !Focal_hasContext()) return FOCAL_LAYER_NONE;
    return Focal_Layer_index(motion->layer);
}

/* Give up one channel's animation. One whose layer is gone went with the
 * layer's owner. */
static void motion_drop(struct Focal_FluidMotion *motion, unsigned int index)
{
    struct Focal_FluidMotionChannel *channel = &motion->channels[index];
    if (channel->flying) {
        const uint16_t layer = motion_layer(motion);
        if (layer != FOCAL_LAYER_NONE) Focal_animationRemove(layer, motion->first + index);
    }
    channel->flying = 0;
}

/* Whether any channel flies or wants to. */
static int motion_busy(const struct Focal_FluidMotion *motion)
{
    unsigned int i;
    for (i = 0; i < motion->count; ++i)
        if (motion->channels[i].flying || (motion->channels[i].request & WANTS_FLIGHT))
            return 1;
    return 0;
}

/* Want a flight for a channel: a new goal for the one under way unless a new
 * target already waits to start. */
static void motion_want(struct Focal_FluidMotionChannel *channel)
{
    if (!(channel->request & WANTS_FLIGHT)) channel->request |= WANTS_CONTINUE;
    channel->request |= WANTS_FLIGHT;
}

/* Ask the table for the flights wanted. They stay wanted until the motion's
 * layer exists, and while time stands still. A flight the table refuses leaves
 * its channel where it was going. */
static void motion_launch(struct Focal_FluidMotion *motion)
{
    const uint16_t layer = motion_layer(motion);
    unsigned int i, wanted = 0, flying = 0;
    for (i = 0; i < motion->count; ++i) {
        wanted |= motion->channels[i].request & WANTS_FLIGHT;
        flying |= motion->channels[i].flying;
    }
    if (!wanted || layer == FOCAL_LAYER_NONE || !(motion_time_scale > 0.0f)) return;
    /* Its animations rest together: every channel passes its own test in the
     * same step, as upstream's animator rests. */
    if (!flying) motion->group = Focal_animationGroup();
    for (i = 0; i < motion->count; ++i) {
        struct Focal_FluidMotionChannel *channel = &motion->channels[i];
        const struct Focal_FluidSpring spring = Focal_FluidMotion_springOf(motion, i);
        const unsigned int request = channel->request;
        struct Focal_AnimationValue shown;
        struct Focal_Flight flight = {0};
        int held;
        if (!(request & WANTS_FLIGHT)) continue;
        channel->request = 0;
        /* The time scale shortens or stretches the spring; velocities are
         * per scaled second on the motion's side. */
        flight.curve = Focal_Curve_springBounce(spring.duration / motion_time_scale,
                                                motion_clamp(spring.bounce, 0.0f, 1.0f),
                                                motion_clamp(spring.settle, 0.0f, 1.0f));
        flight.curve.limits = FOCAL_CURVE_REST_NORM;
        flight.curve.rest_distance = channel->precision;
        flight.target = channel->goal;
        flight.step_cap_ms = MOTION_MAX_STEP_MS * motion_clock_rate;
        flight.group = motion->group;
        if (motion->followed) flight.flags |= FOCAL_FLIGHT_FOLLOWED;
        held = channel->flying && Focal_animationValue(layer, motion->first + i, &shown);
        if (!held || (request & WANTS_VALUE)) {
            flight.flags |= FOCAL_FLIGHT_SET_VALUE;
            flight.value = channel->position;
        }
        if (!held || (request & WANTS_VELOCITY)) {
            flight.flags |= FOCAL_FLIGHT_SET_VELOCITY;
            flight.velocity = channel->velocity * motion_time_scale;
        }
        flight.start_ms = motion->request_ms;
        if (held && shown.phase != FOCAL_ANIMATION_REST) {
            if (request & WANTS_CONTINUE) flight.flags |= FOCAL_FLIGHT_CONTINUE;
            /* A flight the draw is stepping goes on from its last step; one
             * still waiting keeps the time its target was asked for. */
            flight.start_ms = shown.phase == FOCAL_ANIMATION_MOVING ? shown.seen_ms :
                motion->start_ms;
        }
        if (Focal_animate(layer, motion->first + i, &flight)) {
            channel->flying = 0;
            channel->position = channel->goal;
            channel->velocity = 0.0f;
        } else {
            channel->flying = 1;
        }
    }
    if (!motion_busy(motion)) motion->group = 0;
}

void Focal_FluidMotion_attach(struct Focal_FluidMotion *motion, uint32_t layer_id,
                              unsigned int first_channel, int followed)
{
    unsigned int i;
    if (!motion) return;
    if (motion->layer != layer_id || motion->first != first_channel) {
        /* What flew on the old channels flies on from the values last read. */
        for (i = 0; i < motion->count; ++i) {
            if (!motion->channels[i].flying) continue;
            motion_drop(motion, i);
            motion->channels[i].request |= WANTS_FLIGHT;
        }
        motion->layer = layer_id;
        motion->first = (unsigned char)first_channel;
        motion->group = 0;
    }
    motion->followed = followed != 0;
}

int Focal_FluidMotion_init(struct Focal_FluidMotion *motion,
                           const float *values, unsigned int count,
                           const struct Focal_FluidSpringSet *springs,
                           float precision,
                           Focal_FluidMotionRest on_rest, void *context)
{
    unsigned int i;
    if (!motion || !values || !springs || !count ||
        count > FOCAL_FLUID_MOTION_CHANNELS)
        return -1;
    Focal_FluidMotion_release(motion);
    {
        const uint32_t layer = motion->layer;
        const unsigned char first = motion->first, followed = motion->followed;
        *motion = (struct Focal_FluidMotion){0};
        motion->layer = layer;
        motion->first = first;
        motion->followed = followed;
    }
    motion->count = (unsigned char)count;
    motion->springs = *springs;
    motion->on_rest = on_rest;
    motion->context = context;
    for (i = 0; i < count; ++i) {
        motion->channels[i].position = values[i];
        motion->channels[i].goal = values[i];
        motion->channels[i].precision = precision;
    }
    return 0;
}

void Focal_FluidMotion_release(struct Focal_FluidMotion *motion)
{
    unsigned int i;
    if (!motion) return;
    for (i = 0; i < motion->count && i < FOCAL_FLUID_MOTION_CHANNELS; ++i) {
        motion_drop(motion, i);
        motion->channels[i].request = 0;
    }
    motion->count = motion->moving = motion->group = 0;
}

void Focal_FluidMotion_setPrecision(struct Focal_FluidMotion *motion,
                                    unsigned int channel, float precision)
{
    if (motion && channel < motion->count)
        motion->channels[channel].precision = precision;
}

unsigned int Focal_FluidMotion_values(const struct Focal_FluidMotion *motion,
                                      float *out, unsigned int capacity)
{
    unsigned int i, count;
    if (!motion) return 0;
    count = motion->count;
    if (!out || !capacity) return count;
    if (count > capacity) count = capacity;
    for (i = 0; i < count; ++i) out[i] = motion->channels[i].position;
    return count;
}

unsigned int Focal_FluidMotion_velocities(const struct Focal_FluidMotion *motion,
                                          float *out, unsigned int capacity)
{
    unsigned int i, count;
    if (!motion) return 0;
    count = motion->count;
    if (!out || !capacity) return count;
    if (count > capacity) count = capacity;
    for (i = 0; i < count; ++i) out[i] = motion->channels[i].velocity;
    return count;
}

struct Focal_FluidSpring Focal_FluidMotion_springOf(
    const struct Focal_FluidMotion *motion, unsigned int channel)
{
    if (!motion || channel >= motion->count)
        return (struct Focal_FluidSpring){0};
    return motion->springs.per_channel ? motion->springs.channel[channel] :
        motion->springs.shared;
}

/* A target is asked for at `now_ms`: the flight under way keeps the time its
 * own target was asked for. */
static void motion_request(struct Focal_FluidMotion *motion, double now_ms)
{
    if (!motion->moving) motion->start_ms = now_ms;
    motion->request_ms = now_ms;
    /* Its rest is heard by the next Focal_FluidMotion_follow, also when no
     * channel has anywhere to go. */
    motion->moving = 1;
}

void Focal_FluidMotion_to(struct Focal_FluidMotion *motion,
                          const float *target,
                          const struct Focal_FluidSpringSet *springs,
                          double now_ms)
{
    unsigned int i;
    if (!motion || !target) return;
    if (springs) motion->springs = *springs;
    motion_request(motion, now_ms);
    for (i = 0; i < motion->count; ++i) {
        struct Focal_FluidMotionChannel *channel = &motion->channels[i];
        channel->goal = target[i];
        if (!channel->flying && !(channel->request & WANTS_FLIGHT) &&
            channel->position == channel->goal && channel->velocity == 0.0f)
            continue;
        /* A new target is a new flight: bouncy again until it turns. */
        channel->request = (unsigned char)((channel->request | WANTS_FLIGHT) & ~WANTS_CONTINUE);
    }
    motion_launch(motion);
}

void Focal_FluidMotion_setVelocity(struct Focal_FluidMotion *motion,
                                   unsigned int channel, float velocity)
{
    if (!motion || channel >= motion->count) return;
    motion->channels[channel].velocity = velocity;
    motion->channels[channel].request |= WANTS_VELOCITY;
    if (motion->moving) motion_want(&motion->channels[channel]);
}

void Focal_FluidMotion_retarget(struct Focal_FluidMotion *motion,
                                const float *target, double now_ms)
{
    unsigned int i;
    if (!motion || !target) return;
    motion_request(motion, now_ms);
    for (i = 0; i < motion->count; ++i) {
        struct Focal_FluidMotionChannel *channel = &motion->channels[i];
        const int same = channel->goal == target[i];
        channel->goal = target[i];
        /* Its flight is headed there already. */
        if (same && channel->flying) continue;
        if (!channel->flying && !(channel->request & WANTS_FLIGHT) &&
            channel->position == channel->goal && channel->velocity == 0.0f)
            continue;
        motion_want(channel);
    }
    motion_launch(motion);
}

void Focal_FluidMotion_jump(struct Focal_FluidMotion *motion,
                            const float *values, const unsigned char *which,
                            const float *velocity)
{
    unsigned int i;
    if (!motion || !values) return;
    for (i = 0; i < motion->count; ++i) {
        struct Focal_FluidMotionChannel *channel = &motion->channels[i];
        if (which && !which[i]) continue;
        channel->position = values[i];
        channel->request |= WANTS_VALUE;
        if (velocity) {
            channel->velocity = velocity[i];
            channel->request |= WANTS_VELOCITY;
        }
        /* A motion under way goes on to its goal from here. */
        if (motion->moving) motion_want(channel);
    }
}

void Focal_FluidMotion_rest(struct Focal_FluidMotion *motion,
                            const float *values, const unsigned char *which)
{
    unsigned int i;
    if (!motion || !values) return;
    for (i = 0; i < motion->count; ++i) {
        struct Focal_FluidMotionChannel *channel = &motion->channels[i];
        if (which && !which[i]) continue;
        motion_drop(motion, i);
        channel->position = channel->goal = values[i];
        channel->velocity = 0.0f;
        channel->request = 0;
    }
    if (!motion_busy(motion)) motion->moving = motion->group = 0;
}

void Focal_FluidMotion_stop(struct Focal_FluidMotion *motion)
{
    unsigned int i;
    if (!motion) return;
    for (i = 0; i < motion->count; ++i) {
        motion_drop(motion, i);
        motion->channels[i].request = 0;
    }
    motion->moving = motion->group = 0;
}

int Focal_FluidMotion_follow(struct Focal_FluidMotion *motion, double at_ms)
{
    uint16_t layer;
    unsigned int i;
    int busy = 0;
    if (!motion || !motion->count) return 0;
    motion_launch(motion);
    layer = motion_layer(motion);
    for (i = 0; i < motion->count; ++i) {
        struct Focal_FluidMotionChannel *channel = &motion->channels[i];
        struct Focal_AnimationValue shown, ahead;
        if (channel->request & WANTS_FLIGHT) {
            busy = 1;
            continue;
        }
        if (!channel->flying) continue;
        if (layer == FOCAL_LAYER_NONE ||
            !Focal_animationValue(layer, motion->first + i, &shown)) {
            /* Its animation went with its layer's owner: it is where it was
             * going. */
            channel->flying = 0;
            channel->position = channel->goal;
            channel->velocity = 0.0f;
            continue;
        }
        if (shown.phase == FOCAL_ANIMATION_REST) {
            /* The group came to rest: each member is on its target. */
            channel->position = shown.value;
            channel->velocity = 0.0f;
            motion_drop(motion, i);
            continue;
        }
        busy = 1;
        /* The frame being prepared: where the draw will have it then. Its
         * end is heard from the commit that reports it. */
        if (Focal_animationValueAt(layer, motion->first + i, at_ms, &ahead)) shown = ahead;
        channel->position = shown.value;
        if (motion_time_scale > 0.0f) channel->velocity = shown.velocity / motion_time_scale;
    }
    if (busy) {
        motion->moving = 1;
        /* A flight that could not start yet asks again next frame. */
        for (i = 0; i < motion->count; ++i)
            if (motion->channels[i].request & WANTS_FLIGHT) {
                if (layer != FOCAL_LAYER_NONE) Focal_startMotionAt(layer, at_ms);
                break;
            }
        return 1;
    }
    motion->group = 0;
    if (motion->moving) {
        motion->moving = 0;
        if (motion->on_rest) motion->on_rest(motion->context);
    }
    return 0;
}

int Focal_FluidMotion_bind(const struct Focal_FluidMotion *motion, unsigned int channel,
                           uint32_t target_layer, unsigned int property,
                           float offset, float scale, float minimum, float maximum)
{
    uint16_t layer;
    if (!motion || channel >= motion->count || !motion->channels[channel].flying) return -1;
    layer = motion_layer(motion);
    if (layer == FOCAL_LAYER_NONE) return -1;
    return Focal_animationBind(layer, motion->first + channel, target_layer,
                               (enum Focal_AnimatedProperty)property, offset, scale, minimum,
                               maximum);
}
