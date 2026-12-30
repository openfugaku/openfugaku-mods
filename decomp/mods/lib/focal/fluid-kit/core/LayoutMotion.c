#include "LayoutMotion.h"
#include "FluidMath.h"

/* Keyed transitions from Fluid Kit's layout/index.ts (MIT, Copyright (c)
 * 2026 Mikhail Mogilnikov). This engine only receives boxes and aims their
 * springs, which are animations of the layout's owned layer. */
#define TRACKS (FOCAL_FLUID_LAYOUT_ITEMS * 2u)
#define LAYOUT_BOX_PRECISION 0.25f
#define LAYOUT_PRESENCE_PRECISION 0.002f

/* The height takes the layer's first animation channel and each track the
 * next LAYOUT_CHANNELS. What they drive is laid out, so the owner follows. */
void Focal_FluidLayoutMotion_attach(struct Focal_FluidLayoutMotion *layout, uint32_t layer_id)
{
    Focal_FluidMotion_attach(&layout->height, layer_id, 0, 1);
    for (unsigned int i = 0; i < TRACKS; ++i)
        Focal_FluidMotion_attach(&layout->tracks[i].motion, layer_id,
                                 1 + i * LAYOUT_CHANNELS, 1);
}

static struct Focal_FluidLayoutTrack *track_for(struct Focal_FluidLayoutMotion *layout,
                                               uint32_t key)
{
    for (unsigned int i = 0; i < TRACKS; ++i)
        if (layout->tracks[i].key == key) return &layout->tracks[i];
    return 0;
}

static struct Focal_FluidLayoutTrack *available_track(struct Focal_FluidLayoutMotion *layout)
{
    struct Focal_FluidLayoutTrack *faintest_departure = 0;
    for (unsigned int i = 0; i < TRACKS; ++i) {
        struct Focal_FluidLayoutTrack *track = &layout->tracks[i];
        if (!track->key) return track;
        if (!track->present && (!faintest_departure ||
            track->motion.channels[LAYOUT_PRESENCE].position <
                faintest_departure->motion.channels[LAYOUT_PRESENCE].position))
            faintest_departure = track;
    }
    return faintest_departure;
}

static int has_transition(struct Focal_FluidTransition transition)
{
    return transition.has_x || transition.has_y || transition.has_opacity ||
        transition.has_scale || transition.has_blur;
}

struct Focal_FluidLayoutAppearance Focal_FluidLayoutTrack_appearance(
    const struct Focal_FluidLayoutTrack *track)
{
    const struct Focal_FluidTransition transition = track->transition;
    const float presence = track->motion.channels[LAYOUT_PRESENCE].position;
    const float away = 1 - fluid_min(1, fluid_max(0, presence));
    return (struct Focal_FluidLayoutAppearance){
        .x = track->motion.channels[LAYOUT_X].position + (transition.has_x ? transition.x * away : 0),
        .y = track->motion.channels[LAYOUT_Y].position + (transition.has_y ? transition.y * away : 0),
        .opacity = transition.has_opacity ? 1 - (1 - transition.opacity) * away : 1,
        .scale = transition.has_scale ? 1 - (1 - transition.scale) * away : 1,
        .blur = transition.has_blur ? transition.blur * away : 0,
    };
}

static void set_track(struct Focal_FluidLayoutTrack *track,
    const struct Focal_FluidLayoutTarget *box, const struct Focal_FluidSpringSet *springs,
    struct Focal_FluidTransition enter, int animate, int instant_size, double now_ms)
{
    const float target[LAYOUT_CHANNELS] = {box->x, box->y, box->width, box->height, 1};
    const int entering = track->key != box->key;
    if (entering || !animate) {
        const float initial[LAYOUT_CHANNELS] = {box->x, box->y, box->width, box->height,
            animate && has_transition(enter) ? 0 : 1};
        Focal_FluidMotion_init(&track->motion, initial, LAYOUT_CHANNELS,
                              springs, LAYOUT_BOX_PRECISION, 0, 0);
        Focal_FluidMotion_setPrecision(&track->motion, LAYOUT_PRESENCE, LAYOUT_PRESENCE_PRECISION);
    }
    track->key = box->key;
    track->transition = enter;
    track->present = 1;
    if (!animate) return;
    if (instant_size) {
        static const unsigned char size[LAYOUT_CHANNELS] = {
            [LAYOUT_WIDTH] = 1, [LAYOUT_HEIGHT] = 1,
        };
        Focal_FluidMotion_rest(&track->motion, target, size);
    }
    for (unsigned int channel = 0; channel < LAYOUT_CHANNELS; ++channel) {
        if (target[channel] != track->motion.channels[channel].goal) {
            Focal_FluidMotion_to(&track->motion, target, springs, now_ms);
            return;
        }
    }
}

void Focal_FluidLayoutMotion_set(struct Focal_FluidLayoutMotion *layout,
    const struct Focal_FluidLayoutTarget *targets, unsigned int count,
    const struct Focal_FluidLayoutMotionOptions *options, double now_ms)
{
    const struct Focal_FluidSpringSet springs = {.shared = options->spring.duration > 0 ?
        options->spring : Focal_FluidSpring_named(FOCAL_FLUID_SPRING_SNAPPY)};
    const struct Focal_FluidTransition enter = options->enter ? *options->enter :
        Focal_FluidTransition_scale(FOCAL_FLUID_TRANSITION_DEFAULT_SCALE);
    const struct Focal_FluidTransition exit = options->exit ? *options->exit :
        Focal_FluidTransition_scale(FOCAL_FLUID_TRANSITION_DEFAULT_SCALE);
    const int animate = layout->initialized && !options->immediate;
    unsigned char was_present[TRACKS];
    float height = 0;
    for (unsigned int i = 0; i < TRACKS; ++i) {
        was_present[i] = layout->tracks[i].present;
        layout->tracks[i].present = 0;
    }
    /* Match existing keys first. An interrupted departure returns from its
     * current position and keeps its velocity. */
    for (unsigned int i = 0; i < count; ++i) {
        if (!targets[i].key) continue;
        height = fluid_max(height, targets[i].y + targets[i].height);
        struct Focal_FluidLayoutTrack *track = track_for(layout, targets[i].key);
        if (track && !track->present)
            set_track(track, &targets[i], &springs, enter, animate, options->instant_size, now_ms);
    }
    for (unsigned int i = 0; i < TRACKS; ++i) {
        struct Focal_FluidLayoutTrack *track = &layout->tracks[i];
        if (!track->key || track->present) continue;
        if (!animate || !has_transition(exit)) {
            track->key = 0;
            Focal_FluidMotion_stop(&track->motion);
        } else if (was_present[i]) {
            float target[LAYOUT_CHANNELS];
            Focal_FluidMotion_values(&track->motion, target, LAYOUT_CHANNELS);
            track->transition = exit;
            target[LAYOUT_PRESENCE] = 0;
            Focal_FluidMotion_to(&track->motion, target, &springs, now_ms);
        }
    }
    for (unsigned int i = 0; i < count; ++i) {
        if (!targets[i].key || track_for(layout, targets[i].key)) continue;
        struct Focal_FluidLayoutTrack *track = available_track(layout);
        if (track) set_track(track, &targets[i], &springs, enter, animate, options->instant_size, now_ms);
    }
    if (!animate || options->instant_size)
        Focal_FluidMotion_init(&layout->height, &height, 1, &springs, LAYOUT_BOX_PRECISION, 0, 0);
    else if (height != layout->height.channels[0].goal)
        Focal_FluidMotion_to(&layout->height, &height, &springs, now_ms);
    layout->initialized = 1;
    layout->moving = layout->height.moving;
    for (unsigned int i = 0; i < TRACKS; ++i)
        if (layout->tracks[i].key && layout->tracks[i].motion.moving) layout->moving = 1;
}

int Focal_FluidLayoutMotion_follow(struct Focal_FluidLayoutMotion *layout, double now_ms)
{
    layout->moving = Focal_FluidMotion_follow(&layout->height, now_ms);
    for (unsigned int i = 0; i < TRACKS; ++i) {
        struct Focal_FluidLayoutTrack *track = &layout->tracks[i];
        if (!track->key) continue;
        if (Focal_FluidMotion_follow(&track->motion, now_ms)) layout->moving = 1;
        else if (!track->present) track->key = 0;
    }
    return layout->moving;
}
