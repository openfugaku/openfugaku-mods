#ifndef FOCAL_FLUID_SPRING_H
#define FOCAL_FLUID_SPRING_H

/* Spring parameters and presets from Fluid Kit's `springAnimator.ts` and
 * `motion.ts` (MIT, Copyright (c) 2026 Mikhail Mogilnikov). The spring itself
 * is Focal's bouncing curve (Focal_Curve_springBounce), flown on the
 * animation table by a Focal_FluidMotion. */

struct Focal_FluidSpring {
    /* Perceptual duration, seconds. */
    float duration;
    /* Overshoot, 0 (none) to 1; damping ratio is `1 - bounce`. */
    float bounce;
    /* Bounce once the spring has turned for the first time. Equal to `bounce`
     * unless a caller gives another. */
    float settle;
};

/* `springs.smooth`, `snappy`, `bouncy`, `interactive` in that order. */
enum Focal_FluidSpringPreset {
    FOCAL_FLUID_SPRING_SMOOTH,
    FOCAL_FLUID_SPRING_SNAPPY,
    FOCAL_FLUID_SPRING_BOUNCY,
    FOCAL_FLUID_SPRING_INTERACTIVE,
};

/* Fluid Kit's `springs` presets. */
struct Focal_FluidSpring Focal_FluidSpring_named(enum Focal_FluidSpringPreset preset);

/* Tune a preset. `duration` is in seconds; zero keeps the preset duration.
 * Add `extra_bounce` to its bounce, clamped to 0..0.99. */
struct Focal_FluidSpring Focal_FluidSpring_tuned(enum Focal_FluidSpringPreset preset,
                                                 float duration,
                                                 float extra_bounce);

#endif
