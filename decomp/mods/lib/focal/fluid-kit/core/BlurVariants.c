/* Fluid Kit's glass material values. Ported from blur/variants.ts and the
 * computed custom properties in blur/liquid-blur.css (MIT, Copyright (c)
 * 2026 Mikhail Mogilnikov); the contract is in include/Glass.h.
 *
 * The stylesheet's inheritance and `calc()` chain are replaced by one
 * resolver: a caller gives a theme and concrete variants, and gets the fill,
 * blur and light values the browser would have computed. */
#include "Glass.h"


/* The stylesheet's calibration, per theme. */
struct glass_theme {
    float alpha, alpha_clear, tint_alpha, blur, saturate;
    float rim_top, rim_bottom, edge, shadow;
    float shade, shade_size, shade_v, shade_focus;
    float glow, glow_size;
    float fill_r, fill_g, fill_b;
};

static const struct glass_theme glass_light = {
    0.72f, 0.30f, 0.85f, 8.0f, 2.0f,
    0.50f, 0.30f, 0.08f, 0.06f,
    0.06f, 18.0f, 0.40f, 0.65f,
    0.20f, 12.0f,
    1.0f, 1.0f, 1.0f,
};

static const struct glass_theme glass_dark = {
    0.62f, 0.25f, 0.80f, 10.0f, 2.0f,
    0.30f, 0.20f, 0.50f, 0.0f,
    0.25f, 18.0f, 0.40f, 0.65f,
    0.08f, 4.0f,
    /* #3a3a3a */
    58.0f / 255.0f, 58.0f / 255.0f, 58.0f / 255.0f,
};

static float glass_clamp(float v, float lo, float hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

/* The stylesheet's fill opacity: `a_default` at transparency 0.5 and below,
 * `a_clear` at 1, and opaque at 0. */
static float glass_alpha(float a_default, float a_clear, float t)
{
    float alpha = a_default +
        (1.0f - a_default) * (t < 0.5f ? 1.0f - 2.0f * t : 0.0f) -
        (a_default - a_clear) * (t > 0.5f ? 2.0f * t - 1.0f : 0.0f);
    return glass_clamp(alpha, 0.0f, 1.0f);
}

struct Focal_FluidGlassVariants Focal_FluidGlassVariants_defaults(void)
{
    struct Focal_FluidGlassVariants variants = {0};
    variants.transparency = 0.5f;
    variants.depth = 0.5f;
    variants.merge = FOCAL_FLUID_GROUP_MERGE;
    /* The renderer works in native pixels (liquid-blur.css's 1x rule). */
    variants.hair = 1.0f;
    variants.highlight_size = 1;
    variants.swell_scale = 1.1f;
    variants.stretch_strength = 2.0f;
    /* --lb-tint: #007aff */
    variants.tint_color = (Clay_Color){0.0f, 122.0f, 255.0f, 255.0f};
    return variants;
}

struct Focal_FluidGlassVariants Focal_FluidGlassVariants_given(
    const struct Focal_FluidGlassVariants *given)
{
    struct Focal_FluidGlassVariants variants = Focal_FluidGlassVariants_defaults();
    if (!given) return variants;
    variants.clear = given->clear;
    variants.tint = given->tint;
    variants.thumb_refraction = given->thumb_refraction;
    variants.lens = given->lens;
    variants.interactive = given->interactive;
    variants.highlight = given->highlight;
    variants.swell = given->swell;
    variants.stretch = given->stretch;
    if (given->swell_scale != 0) variants.swell_scale = given->swell_scale;
    if (given->stretch_strength != 0 || given->has_stretch_strength) {
        variants.stretch_strength = given->stretch_strength > 0 ? given->stretch_strength : 0;
        variants.has_stretch_strength = 1;
    }
    variants.opaque = given->opaque;
    variants.flat = given->flat;
    if (given->transparency > 0.0f) variants.transparency = given->transparency;
    if (given->depth > 0.0f) variants.depth = given->depth;
    if (given->merge > 0.0f) variants.merge = given->merge;
    if (given->hair > 0.0f) variants.hair = given->hair;
    if (given->highlight_size > 0 || (given->has_highlight_size && given->highlight_size == 0)) {
        variants.has_highlight_size = 1;
        variants.highlight_size = given->highlight_size;
    }
    if (given->tint_color.a > 0.0f) variants.tint_color = given->tint_color;
    return variants;
}

void Focal_FluidGlassVariants_resolve(const struct Focal_FluidGlassVariants *variants,
                                      int dark,
                                      struct Focal_FluidGlassLook *look)
{
    const struct glass_theme *theme = dark ? &glass_dark : &glass_light;
    struct Focal_FluidGlassVariants defaults;
    float t, alpha, blur, color_r, color_g, color_b;
    if (!look) return;
    defaults = Focal_FluidGlassVariants_given(variants);
    variants = &defaults;
    *look = (struct Focal_FluidGlassLook){0};
    /* `--_t: max(transparency, clear ? 1 : 0)` */
    t = variants->opaque ? 0.0f :
        glass_clamp(variants->transparency, 0.0f, 1.0f);
    if (variants->clear && t < 1.0f) t = 1.0f;

    /* The fill's opacity: calibrated at 0.5, opaque at 0, alpha-clear at 1. */
    alpha = glass_alpha(theme->alpha, theme->alpha_clear, t);
    if (variants->tint) {
        color_r = variants->tint_color.r / 255.0f;
        color_g = variants->tint_color.g / 255.0f;
        color_b = variants->tint_color.b / 255.0f;
        /* Tinted: the tint's own alpha calibration, on the same curve. */
        alpha = glass_alpha(theme->tint_alpha, theme->tint_alpha * 0.6f, t);
    } else {
        color_r = theme->fill_r;
        color_g = theme->fill_g;
        color_b = theme->fill_b;
    }
    /* Clay colors are bytes; the stylesheet's arithmetic is 0..1. */
    look->fill = (Clay_Color){color_r * 255.0f, color_g * 255.0f,
                              color_b * 255.0f, alpha * 255.0f};
    look->alpha = alpha;

    /* Clearer glass blurs less: down to 60% at transparency 1; a lens, not at
     * all. */
    const float lens = glass_clamp(variants->lens, 0.0f, 1.0f);
    look->thumb_refraction = variants->thumb_refraction;
    look->refraction = lens * 24.0f; /* logical pixels at full lens strength */
    blur = theme->blur * (1.0f - 0.4f * (t > 0.5f ? 2.0f * t - 1.0f : 0.0f)) *
        (1.0f - lens);
    look->blur = blur;
    look->saturate = theme->saturate;

    /* Depth scales shade, glow and rims: none at 0, double at 1. */
    look->depth_scale = variants->flat ? 0.0f :
        2.0f * glass_clamp(variants->depth, 0.0f, 1.0f);
    /* The group probe reads the stylesheet's computed amounts: ends and rows
     * are the shade at each pair of sides, and reach and rows_reach their
     * lengths; the group's shader needs them. */
    look->ends = look->depth_scale * theme->shade;
    look->rows = look->depth_scale * theme->shade * theme->shade_v;
    look->reach = theme->shade_size;
    look->rows_reach = theme->shade_size * 0.6f;
    look->focus = 2.0f + theme->shade_focus * 4.0f;
    look->shade = theme->shade;
    look->shade_v = theme->shade_v;
    look->shade_size = theme->shade_size;
    look->shade_focus = theme->shade_focus;
    look->glow = theme->glow;
    look->glow_size = theme->glow_size;
    look->rim_top = theme->rim_top;
    look->rim_bottom = theme->rim_bottom;
    look->edge = theme->edge;
    look->shadow = theme->shadow;
    look->press_alpha = dark ? 0.13f : 0.8f;
    look->hair = variants->hair;
    look->shade_color = (Clay_Color){0, 0, 0, 255};
    look->shine_color = (Clay_Color){255, 255, 255, 255};
}

static float glass_mix(float a, float b, float t) { return a + (b - a) * t; }

struct Focal_FluidGlassLook Focal_FluidGlassLook_mix(
    const struct Focal_FluidGlassLook *from, const struct Focal_FluidGlassLook *to,
    float progress, const struct Focal_FluidGlassLook *backdrop)
{
    struct Focal_FluidGlassLook out = *from;
    const float t = glass_clamp(progress, 0.0f, 1.0f);
    const float small_alpha = from->fill.a / 255.0f * (1.0f - t);
    const float big_alpha = to->fill.a / 255.0f * t;
    const float alpha = small_alpha + big_alpha * (1.0f - small_alpha);
#define MIX(field) out.field = glass_mix(from->field, to->field, t)
#define MIX_COLOR(field) do { \
    out.field.r = glass_mix(from->field.r, to->field.r, t); \
    out.field.g = glass_mix(from->field.g, to->field.g, t); \
    out.field.b = glass_mix(from->field.b, to->field.b, t); \
    out.field.a = glass_mix(from->field.a, to->field.a, t); \
} while (0)
    out.fill.a = alpha * 255.0f;
    out.fill.r = alpha > 0.0f ?
        (from->fill.r * small_alpha + to->fill.r * big_alpha * (1.0f - small_alpha)) / alpha : 0;
    out.fill.g = alpha > 0.0f ?
        (from->fill.g * small_alpha + to->fill.g * big_alpha * (1.0f - small_alpha)) / alpha : 0;
    out.fill.b = alpha > 0.0f ?
        (from->fill.b * small_alpha + to->fill.b * big_alpha * (1.0f - small_alpha)) / alpha : 0;
    MIX(alpha); MIX(ends); MIX(rows); MIX(reach); MIX(rows_reach); MIX(focus);
    MIX(shade); MIX(shade_v); MIX(shade_size); MIX(shade_focus); MIX(glow);
    MIX(glow_size); MIX(rim_top); MIX(rim_bottom); MIX(edge);
    MIX(hair); MIX(press_alpha); MIX(depth_scale); MIX_COLOR(shade_color); MIX_COLOR(shine_color);
#undef MIX_COLOR
#undef MIX
    out.alpha = alpha;
    /* The moving shape keeps the larger endpoint's backdrop and outer shadow. */
    out.blur = backdrop->blur;
    out.thumb_refraction = backdrop->thumb_refraction;
    out.refraction = backdrop->refraction;
    out.saturate = backdrop->saturate;
    out.shadow = backdrop->shadow;
    return out;
}

int Focal_FluidGlassVariants_presses(const struct Focal_FluidGlassVariants *variants)
{
    if (!variants) return 0;
    return variants->interactive || variants->highlight || variants->swell ||
        variants->stretch;
}

struct Focal_FluidGlassGroupStyle Focal_FluidGlassVariants_groupStyle(
    float transparency, float depth, float merge)
{
    struct Focal_FluidGlassGroupStyle style = {transparency, depth, merge, 0};
    return style;
}
