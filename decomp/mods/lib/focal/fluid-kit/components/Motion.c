#include "../fluid_kit_internal.h"

/* Motion's SDK previews: the library's springs and transitions, drawn as the
 * tracks a curve editor would show. The springs are Focal's bouncing curve
 * (Focal_Curve_springBounce) with the presets of core/Spring.c; this file
 * only declares how they look. */

#if FOCAL_PREVIEWS
#include "../preview/fluid_preview.h"
#include "../preview/motion_easing.h"
#include "focal_ui.h"
#include "focal_control.h"
#include "focal_curve.h"
#include <string.h>

/* One spring's positions at `samples` points across `duration_ms`, normalized
 * to the travel from 0 to 1. */
static void motion_track(enum Focal_FluidSpringPreset preset, float *out,
                         unsigned int samples, float duration_ms)
{
    const struct Focal_FluidSpring spring = Focal_FluidSpring_named(preset);
    /* The curve a motion flies, evaluated at each sample's time. */
    struct Focal_Curve curve = Focal_Curve_springBounce(spring.duration, spring.bounce,
                                                        spring.settle);
    struct Focal_CurveState state = {0};
    const float step_ms = duration_ms / (float)(samples > 1 ? samples - 1 : 1);
    unsigned int i;
    curve.limits = FOCAL_CURVE_REST_NORM;
    curve.rest_distance = 0.001f;
    for (i = 0; i < samples; ++i) {
        if (i) (void)Focal_Curve_step(&curve, &state, 1.0f, step_ms, 0);
        out[i] = state.value;
    }
}

/* A curve of `samples` points inside a box: x across, y from the bottom. Each
 * point is a filled square joined to the previous one, so the line reads as a
 * strip a couple of pixels thick rather than a scatter of dots. */
static void motion_curve(const char *label, const float *points,
                         unsigned int samples, float width, float height)
{
    const float thickness = 3.0f;
    unsigned int i;
    float previous_x = 0.0f, previous_y = height;
    for (i = 0; i < samples; ++i) {
        float value = points[i];
        float x = width * (float)i / (float)(samples ? samples - 1 : 1);
        float y;
        if (value < -0.4f) value = -0.4f;
        if (value > 1.4f) value = 1.4f;
        y = height - (value + 0.4f) / 1.8f * height;
        /* The segment from the previous sample, widened to the line's
         * thickness. */
        if (i) {
            float left = previous_x < x ? previous_x : x;
            float right = previous_x < x ? x : previous_x;
            float top = (previous_y < y ? previous_y : y) - thickness * 0.5f;
            float bottom = (previous_y < y ? previous_y : y) + thickness * 0.5f;
            if (top < 0.0f) top = 0.0f;
            if (bottom > height) bottom = height;
            CLAY(Focal_idIndexed(Focal_scopeID(), Focal_Fluid_text(label), i), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(right - left + 1.0f),
                                     CLAY_SIZING_FIXED(bottom - top)}},
                .backgroundColor = {120, 190, 255, 255},
                .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                             .offset = {left, top}},
            }) {}
        }
        previous_x = x;
        previous_y = y;
    }
}

FOCAL_PREVIEW("Springs settling on their targets", .component = "Fluid Motion",
              .description = "The bouncy and smooth presets make the same move. Each curve shows position over time.",
              .height = 320) {
    static float bouncy[48], smooth[48];

    (void)props;
    motion_track(FOCAL_FLUID_SPRING_BOUNCY, bouncy, 48, 900.0f);
    motion_track(FOCAL_FLUID_SPRING_SMOOTH, smooth, 48, 900.0f);
    FOCAL_FLUID_PREVIEW_PAGE(.padding = {40, 40, 30, 30}) {
        CLAY(FOCAL_ID("stage"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM, .childGap = 16,
                       .padding = CLAY_PADDING_ALL(22)},
            .backgroundColor = {18, 19, 22, 255},
            .cornerRadius = CLAY_CORNER_RADIUS(22),
        }) {
            CLAY(FOCAL_ID("bouncy"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(600), CLAY_SIZING_FIXED(150)}},
            }) { motion_curve("bouncy", bouncy, 48, 600.0f, 150.0f); }
            CLAY(FOCAL_ID("smooth"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(600), CLAY_SIZING_FIXED(80)}},
            }) { motion_curve("smooth", smooth, 48, 600.0f, 80.0f); }
        }
    }
}
/* MotionCases.astro gives each 40 px dot an 8 px inset at both ends. */
enum { CURVE_WIDTH = 360, CURVE_HEIGHT = 56, CURVE_DOT = 40, CURVE_INSET = 8,
       CURVE_TRAVEL = CURVE_WIDTH - CURVE_DOT - 2 * CURVE_INSET };

/* The spring flies on the stage's first animation channel. The sampled
 * easing's clock flies on the next: a linear flight of its percent, which
 * the easing maps to the dot's place. */
enum { CURVE_EASING_CHANNEL = 1 };

struct curve_demo {
    struct Focal_FluidMotion motion;
    float easing_position, easing_from, target;
    uint32_t stage, dots[2];
    unsigned char easing;
};

/* Each dot is a layer laid out at the start of its lane; motion moves it. */
static void show_dots(const struct curve_demo *demo)
{
    const float positions[] = {demo->motion.channels[0].position, demo->easing_position};
    for (unsigned int i = 0; i < 2; ++i) {
        const uint16_t dot = Focal_Layer_index(demo->dots[i]);
        if (dot != FOCAL_LAYER_NONE) Focal_setLayerPosition(dot, positions[i], 0);
    }
}

static int advance_comparison(void *context, uint16_t layer, double now_ms)
{
    struct curve_demo *demo = context;
    struct Focal_AnimationValue clock;
    float percent = 100;
    const int moving = Focal_FluidMotion_follow(&demo->motion, now_ms);
    if (demo->easing && Focal_animationValue(layer, CURVE_EASING_CHANNEL, &clock)) {
        if (clock.phase == FOCAL_ANIMATION_REST) {
            Focal_animationRemove(layer, CURVE_EASING_CHANNEL);
            demo->easing = 0;
        } else if (Focal_animationValueAt(layer, CURVE_EASING_CHANNEL, now_ms, &clock)) {
            percent = clock.value;
        }
    } else {
        demo->easing = 0;
    }
    const float progress = Focal_FluidPreview_easing(0, percent);
    demo->easing_position = demo->easing_from + progress * (demo->target - demo->easing_from);
    show_dots(demo);
    return moving || percent < 100;
}

static int place_comparison(void *context, uint16_t layer, double now_ms)
{
    (void)layer;
    (void)now_ms;
    show_dots(context);
    return 0;
}

static void comparison_target(struct curve_demo *demo, float target)
{
    const uint16_t stage = Focal_Layer_index(demo->stage);
    struct Focal_Flight clock = {0};
    if (demo->target == target) return;
    demo->easing_from = demo->easing_position;
    demo->target = target;
    Focal_FluidMotion_to(&demo->motion, &demo->target, 0, Focal_nowMs());
    clock.curve = Focal_Curve_timed(FOCAL_FLUID_PREVIEW_BOUNCY_MS, FOCAL_EASE_LINEAR);
    clock.target = 100;
    clock.flags = FOCAL_FLIGHT_SET_VALUE | FOCAL_FLIGHT_FOLLOWED;
    clock.start_ms = Focal_nowMs();
    demo->easing = !Focal_animate(stage, CURVE_EASING_CHANNEL, &clock);
    /* Without the table the dot goes straight there. */
    if (!demo->easing) demo->easing_position = target;
    Focal_relayout(demo);
}

static void move_comparison(void *context)
{
    struct curve_demo *demo = context;
    comparison_target(demo, demo->target ? 0 : CURVE_TRAVEL);
}

static void tap_comparison(void *context, uint32_t element)
{
    (void)element;
    move_comparison(context);
}

static uint32_t comparison_track(const char *name, Clay_Color color)
{
    uint32_t dot_id = 0;
    FOCAL_KEYED(name) FOCAL_FLUID_GLASS("track", .width = CURVE_WIDTH,
                                         .height = CURVE_HEIGHT, .dark = 1) {
        CLAY(FOCAL_ID("lane"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .childAlignment = {CLAY_ALIGN_X_CENTER, CLAY_ALIGN_Y_CENTER}},
        }) {
            const Clay_ElementId dot = FOCAL_ID("dot");
            dot_id = dot.id;
            FOCAL_LAYER(dot,
                .layout = {.sizing = {CLAY_SIZING_FIXED(CURVE_DOT), CLAY_SIZING_FIXED(CURVE_DOT)}},
                .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {CURVE_INSET, CURVE_INSET}},
                .backgroundColor = color, .cornerRadius = CLAY_CORNER_RADIUS(CURVE_DOT / 2)) {}
            CLAY_TEXT(Focal_Fluid_text(name), CLAY_TEXT_CONFIG({
                .fontSize = 13, .textColor = {230, 230, 235, 216}, .wrapMode = CLAY_TEXT_WRAP_NONE,
            }));
        }
    }
    return dot_id;
}

FOCAL_PREVIEW("Spring and sampled easing", .component = "Fluid Motion",
              .backdrop = "decomp/mods/lib/focal/fluid-kit/preview/backdrops/silk-dark.png",
              .actions = "motion-curve:across motion-curve:back",
              .description = "Send both dots across and back. The blue dot runs the Focal spring; the orange dot follows Fluid Kit's sampled easing.",
              .height = 240) {
    (void)props;
    FOCAL_COMPONENT(CurveDemo) {
        struct curve_demo *demo = FOCAL_STATE(struct curve_demo);
        if (!demo) return;
        const Clay_ElementId stage = FOCAL_ID("curve comparison");
        demo->stage = stage.id;
        /* The dot is laid out from the spring, so the owner follows. */
        Focal_FluidMotion_attach(&demo->motion, stage.id, 0, 1);
        if (!demo->motion.count) {
            const float origin = 0;
            const struct Focal_FluidSpringSet spring = {.shared = Focal_FluidSpring_named(FOCAL_FLUID_SPRING_BOUNCY)};
            if (Focal_FluidMotion_init(&demo->motion, &origin, 1, &spring, 0.25f, 0, 0)) return;
        }
        const struct Focal_ControlProps control = {
            .on_accept = move_comparison, .on_tap = tap_comparison, .context = demo,
        };
        FOCAL_FLUID_PREVIEW_PHOTO_PAGE() {
            FOCAL_CONTROL(FOCAL_ID("change direction"), &control,
                          .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                          .childAlignment = {CLAY_ALIGN_X_CENTER, CLAY_ALIGN_Y_CENTER}) {
                FOCAL_LAYER(stage, .interactive = true, .layout = {
                    .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                    .layoutDirection = CLAY_TOP_TO_BOTTOM, .childGap = 12,
                    .childAlignment = {CLAY_ALIGN_X_CENTER, CLAY_ALIGN_Y_CENTER},
                }) {
                    demo->dots[0] = comparison_track("Focal spring", (Clay_Color){10, 132, 255, 255});
                    demo->dots[1] = comparison_track("Sampled easing", (Clay_Color){255, 159, 10, 255});
                }
            }
        }
        Focal_own(stage.id, 0, advance_comparison, place_comparison, demo);
        const char *command;
        while ((command = Focal_Preview_nextAction()))
            comparison_target(demo, strcmp(command, "motion-curve:across") == 0 ? CURVE_TRAVEL : 0);
    }
}
#endif
