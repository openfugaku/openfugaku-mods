/* Fluid Kit's press feedback for glass: the measurements and springs behind
 * highlight, swell and stretch. Ported from blur/interaction.ts (MIT,
 * Copyright (c) 2026 Mikhail Mogilnikov); the contract is in
 * include/Glass.h.
 *
 * Upstream installs one document listener and writes inline CSS. Focal
 * attaches the press to the glass's own layer, whose animations its springs
 * are, and its placement applies the transform of the frame it prepares to
 * layers and the highlight. */
#include "Glass.h"
#include "Motion.h"

#include "FluidMath.h"

struct Focal_FluidPressStyle Focal_FluidPressStyle_defaults(void)
{
    struct Focal_FluidPressStyle style;
    style.follow = (struct Focal_FluidSpring){0.22f, 0.0f, 0.0f};
    style.settle = (struct Focal_FluidSpring){0.5f, 0.5f, 0.5f};
    style.swell_spring = (struct Focal_FluidSpring){0.42f, 0.22f, 0.22f};
    style.light_in = (struct Focal_FluidSpring){0.12f, 0.0f, 0.0f};
    style.light_out = (struct Focal_FluidSpring){0.42f, 0.0f, 0.0f};
    return style;
}

static float press_clamp(float v, float lo, float hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

float Focal_FluidPress_sizeRatio(const struct Focal_FluidPressBox *box)
{
    if (!box || box->width <= 0.0f || box->height <= 0.0f) return 1.0f;
    return FOCAL_FLUID_PRESS_REFERENCE_SIZE / fluid_sqrt(box->width * box->height);
}

float Focal_FluidPress_give(const struct Focal_FluidPressBox *box)
{
    return press_clamp(fluid_sqrt(Focal_FluidPress_sizeRatio(box)),
                       FOCAL_FLUID_PRESS_MIN_GIVE,
                       FOCAL_FLUID_PRESS_MAX_GIVE);
}

float Focal_FluidPress_swellGive(const struct Focal_FluidPressBox *box)
{
    return press_clamp(Focal_FluidPress_sizeRatio(box),
                       FOCAL_FLUID_PRESS_MIN_SWELL_GIVE,
                       FOCAL_FLUID_PRESS_MAX_SWELL_GIVE);
}

float Focal_FluidPress_lightReach(const struct Focal_FluidPressBox *box)
{
    if (!box) return FOCAL_FLUID_PRESS_MIN_LIGHT_REACH;
    const float width = box->layout_width > 0 ? box->layout_width : box->width;
    const float height = box->layout_height > 0 ? box->layout_height : box->height;
    return press_clamp(FOCAL_FLUID_PRESS_LIGHT_REACH * fluid_sqrt(width * height),
                       FOCAL_FLUID_PRESS_MIN_LIGHT_REACH,
                       FOCAL_FLUID_PRESS_MAX_LIGHT_REACH);
}

struct Focal_FluidSpring Focal_FluidPress_weigh(struct Focal_FluidSpring spring,
                                                 float give)
{
    if (give <= 0.0f) give = 1.0f;
    spring.duration /= fluid_sqrt(fluid_sqrt(give));
    spring.bounce = press_clamp(spring.bounce * give, 0.0f, 0.7f);
    spring.settle = spring.bounce;
    return spring;
}

float Focal_FluidPress_rubber(float d, float max)
{
    return max * d / (fluid_abs(d) + FOCAL_FLUID_PRESS_SOFTNESS);
}

void Focal_FluidPress_stretchScale(float x, float y, float *scale_x,
                                   float *scale_y)
{
    float sx = 1.0f + FOCAL_FLUID_PRESS_MAX_STRETCH * fluid_abs(x) /
        FOCAL_FLUID_PRESS_MAX_OFFSET;
    float sy = 1.0f + FOCAL_FLUID_PRESS_MAX_STRETCH * fluid_abs(y) /
        FOCAL_FLUID_PRESS_MAX_OFFSET;
    const float n = fluid_sqrt(sx * sy);
    if (scale_x) *scale_x = sx / n;
    if (scale_y) *scale_y = sy / n;
}

/* The springs' animation channels on the pressed layer. */
enum { PRESS_FOLLOW_CHANNEL = 0, PRESS_LIGHT_CHANNEL = 2, PRESS_SWELL_CHANNEL = 3 };

void Focal_FluidPress_attach(struct Focal_FluidPress *press, uint32_t layer_id)
{
    if (!press) return;
    /* The layer's placement runs again while a spring moves. */
    Focal_FluidMotion_attach(&press->follow, layer_id, PRESS_FOLLOW_CHANNEL, 0);
    Focal_FluidMotion_attach(&press->light, layer_id, PRESS_LIGHT_CHANNEL, 0);
    Focal_FluidMotion_attach(&press->swell, layer_id, PRESS_SWELL_CHANNEL, 0);
}

static void press_setSprings(struct Focal_FluidMotion *motion, float value,
                             const struct Focal_FluidSpring *spring,
                             double now_ms)
{
    struct Focal_FluidSpringSet set = {0};
    set.shared = *spring;
    Focal_FluidMotion_to(motion, &value, &set, now_ms);
}

int Focal_FluidPress_begin(struct Focal_FluidPress *press,
                           const struct Focal_FluidPressBox *box,
                           const struct Focal_FluidGlassVariants *variants,
                           float x, float y, int touch, double now_ms)
{
    struct Focal_FluidSpringSet set = {0};
    const float origin[2] = {0.0f, 0.0f};
    if (!press || !box || !variants || box->width <= 0.0f || box->height <= 0.0f)
        return -1;
    const struct Focal_FluidGlassVariants settings = Focal_FluidGlassVariants_given(variants);
    const float give = Focal_FluidPress_give(box);
    press->box = *box;
    press->style = Focal_FluidPressStyle_defaults();
    press->start_x = x;
    press->start_y = y;
    press->light_x = x;
    press->light_y = y;
    press->light_on = variants->highlight || variants->interactive;
    press->light_reach = Focal_FluidPress_lightReach(box);
    press->swell_on = (variants->swell || variants->interactive) &&
        !press->reduced_motion;
    press->stretch_axis = variants->stretch ? variants->stretch :
        (variants->interactive ? FOCAL_FLUID_STRETCH_BOTH : FOCAL_FLUID_STRETCH_NONE);
    press->stretch_on = press->stretch_axis != FOCAL_FLUID_STRETCH_NONE &&
        settings.stretch_strength > 0 && !press->reduced_motion;
    press->inside = 1;
    press->max_offset = FOCAL_FLUID_PRESS_MAX_OFFSET *
        (press->stretch_on ? settings.stretch_strength : 0.0f) * give;
    /* Reuse springs still settling from the previous contact. Keep the
     * current position and velocity as a new press changes their goals. */
    press->style.follow = Focal_FluidPress_weigh(press->style.follow, give);
    set.shared = press->style.follow;
    if (!press->follow.count || !press->stretch_on)
        Focal_FluidMotion_init(&press->follow, origin, 2, &set, 0.01f, 0, 0);

    press->settle = Focal_FluidPress_weigh(press->style.settle, give);
    set.shared = press->style.light_out;
    if (!press->light.count || !press->light_on)
        Focal_FluidMotion_init(&press->light, origin, 1, &set, 0.01f, 0, 0);

    if (!press->swell_on || (!press->swell.moving && !press->swell.channels[0].position)) {
        press->grow = press->swell_on ? (settings.swell_scale - 1.0f) *
            Focal_FluidPress_swellGive(box) : 0.0f;
        set.shared = Focal_FluidPress_weigh(press->style.swell_spring, give);
        Focal_FluidMotion_init(&press->swell, origin, 1, &set, 0.01f, 0, 0);
    }
    press->shown = 0;
    if (!touch) Focal_FluidPress_show(press, now_ms);
    return 0;
}

void Focal_FluidPress_show(struct Focal_FluidPress *press, double now_ms)
{
    if (!press) return;
    press->shown = 1;
    if (press->light_on)
        press_setSprings(&press->light, 1.0f, &press->style.light_in, now_ms);
    if (press->swell_on)
        press_setSprings(&press->swell, 1.0f, &press->swell.springs.shared, now_ms);
}

void Focal_FluidPress_move(struct Focal_FluidPress *press, float x, float y,
                           double now_ms)
{
    float pull_x, pull_y;
    if (!press) return;
    press->inside =
        fluid_abs(x - press->box.cx) < press->box.width * 0.5f +
            FOCAL_FLUID_PRESS_SLOP &&
        fluid_abs(y - press->box.cy) < press->box.height * 0.5f +
            FOCAL_FLUID_PRESS_SLOP;
    press->light_x = x;
    press->light_y = y;
    if (!press->stretch_on) return;
    pull_x = press->stretch_axis != FOCAL_FLUID_STRETCH_Y ?
        Focal_FluidPress_rubber(x - press->start_x, press->max_offset) : 0.0f;
    pull_y = press->stretch_axis != FOCAL_FLUID_STRETCH_X ?
        Focal_FluidPress_rubber(y - press->start_y, press->max_offset) : 0.0f;
    {
        const float values[2] = {pull_x, pull_y};
        press->follow.springs.shared = press->style.follow;
        Focal_FluidMotion_to(&press->follow, values, 0, now_ms);
    }
}

int Focal_FluidPress_end(struct Focal_FluidPress *press, int cancelled,
                         double now_ms)
{
    int activates;
    if (!press) return 0;
    activates = !cancelled && press->inside;
    if (press->light_on)
        press_setSprings(&press->light, 0.0f, &press->style.light_out, now_ms);
    if (press->swell_on) {
        const float zero_value = 0.0f;
        Focal_FluidMotion_to(&press->swell, &zero_value, 0, now_ms);
    }
    if (press->stretch_on) {
        const float values[2] = {0.0f, 0.0f};
        struct Focal_FluidSpringSet set = {0};
        set.shared = press->settle;
        Focal_FluidMotion_to(&press->follow, values, &set, now_ms);
    }
    return activates;
}

int Focal_FluidPress_follow(struct Focal_FluidPress *press, double now_ms,
                            struct Focal_FluidPressTransform *out)
{
    int moving = 0;
    float swell = 0.0f, light = 0.0f;
    float sx = 1.0f, sy = 1.0f;
    if (!press) return 0;
    if (press->stretch_on) {
        moving |= Focal_FluidMotion_follow(&press->follow, now_ms);
    }
    Focal_FluidMotion_follow(&press->light, now_ms);
    Focal_FluidMotion_values(&press->light, &light, 1);
    if (press->swell_on) {
        moving |= Focal_FluidMotion_follow(&press->swell, now_ms);
        Focal_FluidMotion_values(&press->swell, &swell, 1);
    }
    if (press->stretch_on) {
        Focal_FluidPress_stretchScale(press->follow.channels[0].position,
                                      press->follow.channels[1].position,
                                      &sx, &sy);
    }
    if (press->grow != 0.0f) {
        const float k = 1.0f + press->grow * swell;
        sx *= k;
        sy *= k;
    }
    if (out) {
        const float width = press->box.width * sx > 0.0f ?
            press->box.width * sx : 1.0f;
        const float height = press->box.height * sy > 0.0f ?
            press->box.height * sy : 1.0f;
        out->x = press->follow.channels[0].position;
        out->y = press->follow.channels[1].position;
        out->scale_x = sx;
        out->scale_y = sy;
        out->light_x = press_clamp((press->light_x - press->box.cx -
                                    out->x) / width + 0.5f, 0.0f, 1.0f) * 100.0f;
        out->light_y = press_clamp((press->light_y - press->box.cy -
                                    out->y) / height + 0.5f, 0.0f, 1.0f) * 100.0f;
        out->light_reach = press->light_reach;
        out->light = press->light_on ? light : 0.0f;
    }
    return moving || press->light.moving || press->swell.moving;
}

void Focal_FluidPress_setReducedMotion(struct Focal_FluidPress *press, int reduced)
{
    if (!press || press->reduced_motion == !!reduced) return;
    press->reduced_motion = !!reduced;
    if (reduced) {
        const float still[2] = {0, 0};
        Focal_FluidMotion_stop(&press->follow);
        Focal_FluidMotion_jump(&press->follow, still, 0, still);
        Focal_FluidMotion_stop(&press->swell);
        Focal_FluidMotion_jump(&press->swell, still, 0, still);
        press->stretch_on = press->swell_on = 0;
    }
}
