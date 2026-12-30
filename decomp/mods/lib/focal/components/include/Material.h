#ifndef FOCAL_MATERIAL_H
#define FOCAL_MATERIAL_H

#include <stdint.h>
#include "clay.h"
#include "focal_layer_layout.h"

enum Focal_MaterialLook {
    FOCAL_MATERIAL_GLASS,
    FOCAL_MATERIAL_HIGH_CONTRAST,
    FOCAL_MATERIAL_FUJIMOD,
};

/* Effects a Glass material may suppress. Zero keeps the default look. */
enum Focal_GlassEffect {
    FOCAL_GLASS_TRANSLUCENCY = 1u << 0,
    FOCAL_GLASS_GLINT = 1u << 1,
    FOCAL_GLASS_VOLUME = 1u << 2, /* shade inside Liquid Blur panes */
    FOCAL_GLASS_BACKDROP = 1u << 3,
    FOCAL_GLASS_EFFECTS = FOCAL_GLASS_TRANSLUCENCY | FOCAL_GLASS_GLINT |
        FOCAL_GLASS_VOLUME | FOCAL_GLASS_BACKDROP,
};

struct Focal_MaterialOptions {
    uint8_t look;             /* enum Focal_MaterialLook */
    uint8_t glass_opacity;    /* 0–100 */
    uint8_t glass_contrast;   /* 0–150 */
    uint8_t glass_lightness;  /* 0–100; 50 preserves the original palette */
    uint8_t rounded;
    uint8_t uppercase;
    uint8_t mark_chosen;      /* the chosen option in the look's mark color */
    uint8_t disabled_glass_effects; /* enum Focal_GlassEffect mask */
    uint8_t glass_quality_loss; /* 0–100. Zero preserves full rendering detail. */
};

/* Rendering quality, from 0 for least work to 1 for full detail. A material
 * initialized without a quality setting uses 1. Effects remain independent. */
static inline void Focal_Material_setGlassQuality(struct Focal_MaterialOptions *options, float quality)
{
    if (!(quality >= 0)) quality = 0;
    if (quality > 1) quality = 1;
    options->glass_quality_loss = (uint8_t)((1 - quality) * 100 + 0.5f);
}

static inline float Focal_Material_glassQuality(struct Focal_MaterialOptions options)
{
    return options.glass_quality_loss < 100 ? (100 - options.glass_quality_loss) / 100.0f : 0;
}

enum Focal_MaterialRole {
    FOCAL_SURFACE_COLUMN,
    FOCAL_SURFACE_PANEL,
    FOCAL_SURFACE_CHIP,
    FOCAL_SURFACE_TRACK,
    FOCAL_SURFACE_FOCUS,
    FOCAL_SURFACE_DIVIDER,
    FOCAL_SURFACE_ACCENT,
    FOCAL_SURFACE_CONFIRM,
    FOCAL_SURFACE_TITLE,
    FOCAL_SURFACE_TEXT_AREA,
    FOCAL_SURFACE_TRAY,
    FOCAL_SURFACE_KEY,
    FOCAL_SURFACE_SPECIAL_KEY,
    FOCAL_SURFACE_KEY_FOCUS,
    FOCAL_SURFACE_WELL,     /* the recessed strip a card's scale runs in */
    FOCAL_SURFACE_MARK,     /* a scale's fixed center mark */
    /* The chosen option of a multiple choice control, and the section in
     * view on a rail: a plate, and the ink on it. */
    FOCAL_SURFACE_CHOSEN,
    /* The camera menus' option panel, which fly-outs use: the panel, its
     * cursor row, the rule between rows and the current choice's check. */
    FOCAL_SURFACE_POPUP,
    FOCAL_SURFACE_POPUP_CURSOR,
    FOCAL_SURFACE_POPUP_SEPARATOR,
    FOCAL_SURFACE_POPUP_CHECK,
};

struct Focal_Material {
    Clay_Color fill;
    Clay_BorderElementConfig edge;
    /* 1 px lines just inside the top and bottom edges: Glass's glint, the
     * Fujimod look's lit and shaded plate edges, an engraved divider's light
     * line under its dark one. */
    Clay_Color top_line, bottom_line;
    /* A recessed surface's inner shadow: a band `top_shade_height` pixels
     * tall just inside the top edge, shading from `top_shade` to clear. */
    Clay_Color top_shade;
    uint8_t top_shade_height;
    /* Text and artwork on the surface; zero alpha keeps the theme's text. */
    Clay_Color ink;
    /* The Fujimod look's plates shade from top to bottom, drawn in place of
     * fill. That look's corners are square. */
    const struct Focal_LayerGradient *gradient;
};

/* An element's fill in `surface`, inside CLAY({...}). */
#define FOCAL_MATERIAL_FILL(surface) \
    .backgroundColor = (surface).gradient ? (Clay_Color){0} : (surface).fill, \
    .custom = {.customData = Focal_LayerLayout_gradient((surface).gradient)}

struct Focal_Material Focal_Material_surface(struct Focal_MaterialOptions options,
                                            enum Focal_MaterialRole role);
Clay_CornerRadius Focal_Material_corners(struct Focal_MaterialOptions options, float radius);
/* The surface's top shade and its top and bottom lines inside the element
 * being declared, `inset` (its corner radius) short of each side. */
void Focal_Material_lines(struct Focal_Material surface, float inset);
void Focal_Material_textCase(struct Focal_MaterialOptions options, char *text);

#endif
