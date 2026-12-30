#include "Spring.h"

struct Focal_FluidSpring Focal_FluidSpring_named(enum Focal_FluidSpringPreset preset)
{
    switch (preset) {
    case FOCAL_FLUID_SPRING_SMOOTH: return (struct Focal_FluidSpring){0.30f, 0.0f, 0.0f};
    case FOCAL_FLUID_SPRING_SNAPPY: return (struct Focal_FluidSpring){0.26f, 0.15f, 0.15f};
    case FOCAL_FLUID_SPRING_BOUNCY: return (struct Focal_FluidSpring){0.36f, 0.30f, 0.30f};
    default: return (struct Focal_FluidSpring){0.15f, 0.14f, 0.14f};
    }
}

struct Focal_FluidSpring Focal_FluidSpring_tuned(enum Focal_FluidSpringPreset preset,
                                                 float duration,
                                                 float extra_bounce)
{
    struct Focal_FluidSpring spring = Focal_FluidSpring_named(preset);
    if (duration > 0.0f) spring.duration = duration;
    spring.bounce = spring.bounce + extra_bounce;
    if (spring.bounce > 0.99f) spring.bounce = 0.99f;
    if (spring.bounce < 0.0f) spring.bounce = 0.0f;
    /* Upstream's preset returns only duration and bounce, and the animator
     * takes settle = bounce; a tuned spring follows the tuned bounce. */
    spring.settle = spring.bounce;
    return spring;
}
