#ifndef FOCAL_FLUID_GLASS_H
#define FOCAL_FLUID_GLASS_H
#include "clay.h"
#include "Spring.h"
#include "Motion.h"
#include "Box.h"
/* Glass gives Focal content a translucent fill, rims, and press feedback.
 * Place it over artwork with `Focal_Image` as a sibling behind the pane. Set
 * `dark` for a dark backdrop, and `variants.opaque` for a solid fill.
 *
 *   FOCAL_FLUID_GLASS("action", .width = 176, .height = 48,
 *       .variants.interactive = 1, .dark = 1) {
 *       FOCAL_FLUID_GLASS_LABEL(.label = "Select");
 *   }
 *
 * Use `FOCAL_FLUID_GLASS_GROUP` around nearby panes to draw their merged
 * outline with one fill and rim. Both use the current Focal theme's
 * `disabled_glass_effects` mask for translucency, glint, volume shade, and
 * backdrop filtering where the renderer can sample its target.
 *
 * For a camera-menu presentation, set the active theme's material.look to
 * FOCAL_MATERIAL_FUJIMOD. Panes draw as ordinary Focal surfaces, groups lay
 * out their children without merging them, and Lift uses a plain scrim. */

/* Glass material parameters, based on Fluid Kit's `blur/variants.ts` and
 * `liquid-blur.css`. */

struct Focal_FluidRGB {
    float r, g, b;
};

enum Focal_FluidGlassStretch {
    FOCAL_FLUID_STRETCH_NONE = 0,
    FOCAL_FLUID_STRETCH_BOTH = 1,
    FOCAL_FLUID_STRETCH_X = 2,
    FOCAL_FLUID_STRETCH_Y = 3,
};

struct Focal_FluidGlassVariants {
    unsigned char clear, tint, interactive, highlight, swell;
    unsigned char stretch; /* enum Focal_FluidGlassStretch */
    /* Zero numeric values use defaults. `opaque` and `flat` select the valid
     * zero endpoints for transparency and depth. */
    unsigned char opaque;  /* transparency 0: the fill is solid */
    unsigned char flat;    /* depth 0: no shade, glow or rims */
    unsigned char thumb_refraction; /* Preserve a thin central rail through a held thumb. */
    float lens;            /* 0 full blur, 1 clear with full refraction */
    float transparency;    /* 0 opaque, 0.5 default, 1 clear */
    float depth;           /* 0 flat, 0.5 default, 1 pronounced */
    float merge;           /* pixels; 18 unless given */
    float hair;            /* one device pixel; 1.0 on a 1x screen */
    Clay_Color tint_color; /* Tint applied when tint is set. */
    float highlight_size;  /* Multiplier on the measured radius, default 1. */
    float swell_scale;       /* Pressed scale at the reference size, default 1.1. */
    float stretch_strength;  /* Drag pull strength at the reference size, default 2. */
    unsigned char has_stretch_strength; /* Set with strength 0 to disable the pull. */
    unsigned char has_highlight_size; /* Set with size 0 for the wash alone. */
};

struct Focal_FluidGlassLook;

/* Radius in pixels that fits as a capsule at normal pane sizes. */
#define FOCAL_FLUID_GLASS_CAPSULE 10000.0f

/* Number of falloff stops on each side of the volume profile. */
#define FOCAL_FLUID_GLASS_SHADE_STOPS 9u

/* Pane layout and material options. Width and height zero fit the content;
 * dimensions, radius, gap, and padding are in layout pixels. A zero radius
 * selects a capsule unless `has_corners` is set. */
struct Focal_FluidGlassProps {
    struct Focal_FluidGlassVariants variants;
    const struct Focal_FluidGlassLook *resolved_look; /* Optional borrowed material. */
    unsigned short width, height, radius; /* layout pixels; zero size fits content */
    Clay_Padding padding;
    unsigned char dark;
    unsigned char column;       /* stack the content top to bottom */
    unsigned short gap; /* layout pixels */
    unsigned char pointer_only; /* Parent control owns keyboard focus and activation. */
    unsigned char touchable;    /* the layer takes touches */
    unsigned char reduced_motion; /* retain highlight, disable swell and stretch */
    unsigned char has_corners;     /* Use the four radii instead of the capsule or radius. */
    struct Focal_FluidRadii corners; /* Independent corners on a standalone pane. */
};

/* Root layout and material options for panes sharing one surface. */
struct Focal_FluidGlassGroupProps {
    unsigned short width, height, radius;
    Clay_Padding padding;
    Clay_Color background;      /* 0 alpha: the group's own material */
    float transparency, depth, merge, lens; /* normalized amounts; merge in pixels */
    unsigned char no_merge;    /* zero merge distance, keeping overlaps unified */
    unsigned char dark;
    unsigned char column;
    unsigned short gap; /* layout pixels */
};

/* Open a pane or group; pair each call with its corresponding close call
 * around the content in the same layout pass. */
void Focal_FluidGlass_open(struct Focal_FluidGlassProps props);
void Focal_FluidGlass_close(void);
void Focal_FluidGlassGroup_open(struct Focal_FluidGlassGroupProps props);
void Focal_FluidGlassGroup_close(void);
#define FOCAL_FLUID_GLASS(name, ...) \
    FOCAL_KEYED(name) \
        for (int focal__glass = (Focal_FluidGlass_open((struct Focal_FluidGlassProps){__VA_ARGS__}), 1); \
             focal__glass; Focal_FluidGlass_close(), focal__glass = 0)
#define FOCAL_FLUID_GLASS_GROUP(name, ...) \
    FOCAL_KEYED(name) \
        for (int focal__glass_group = (Focal_FluidGlassGroup_open((struct Focal_FluidGlassGroupProps){__VA_ARGS__}), 1); \
             focal__glass_group; Focal_FluidGlassGroup_close(), focal__glass_group = 0)

/* A centered label in a glass box: the common control. */
struct Focal_FluidGlassLabelProps {
    struct Focal_FluidGlassProps glass;
    const char *label;
    Clay_Color label_color;     /* 0 alpha: the material's text color */
    unsigned short size;        /* text size, 17 unless given */
};
void Focal_FluidGlassLabel(struct Focal_FluidGlassLabelProps props);
#define FOCAL_FLUID_GLASS_LABEL(...) \
    Focal_FluidGlassLabel((struct Focal_FluidGlassLabelProps){__VA_ARGS__})

/* Resolved material values. Colors use Clay_Color; blur and size fields are
 * in pixels, and alpha fields are normalized. */
struct Focal_FluidGlassLook {
    Clay_Color fill;
    float blur, saturate, refraction;
    unsigned char thumb_refraction;
    float alpha;
    float ends, rows, reach, rows_reach, focus;
    float shade, shade_v, shade_size, shade_focus;
    float glow, glow_size;
    float rim_top, rim_bottom, edge, shadow, hair;
    float press_alpha; /* opacity at the center of a fully pressed highlight */
    float depth_scale;
    Clay_Color shade_color, shine_color;
};

/* Return the default variants: transparency and depth 0.5, merge 18 pixels,
 * blue tint, white fill, and light theme colors. */
struct Focal_FluidGlassVariants Focal_FluidGlassVariants_defaults(void);

/* Copy `given` and fill fields that use defaults. Null `given` selects all
 * defaults. */
struct Focal_FluidGlassVariants Focal_FluidGlassVariants_given(
    const struct Focal_FluidGlassVariants *given);

/* Resolve `variants` for the selected theme into caller-owned `look`. */
void Focal_FluidGlassVariants_resolve(const struct Focal_FluidGlassVariants *variants,
                                      int dark,
                                      struct Focal_FluidGlassLook *look);
/* Interpolate material values from `from` to `to` by `progress` (0..1),
 * compositing over `backdrop`. Inputs are borrowed for the call. */
struct Focal_FluidGlassLook Focal_FluidGlassLook_mix(
    const struct Focal_FluidGlassLook *from, const struct Focal_FluidGlassLook *to,
    float progress, const struct Focal_FluidGlassLook *backdrop);

/* Return nonzero when any press behavior is enabled. */
int Focal_FluidGlassVariants_presses(const struct Focal_FluidGlassVariants *variants);

/* Material values for a glass group; transparency and depth are normalized,
 * merge is in pixels. */
struct Focal_FluidGlassGroupStyle {
    float transparency, depth, merge, lens;
};
struct Focal_FluidGlassGroupStyle Focal_FluidGlassVariants_groupStyle(
    float transparency, float depth, float merge);

/* Resolved group material and the margin in pixels needed around its surface. */
struct Focal_FluidGlassGroup {
    struct Focal_FluidGlassGroupStyle style;
    struct Focal_FluidGlassLook look;
    float margin;
};
/* Resolve a group style for the light or dark theme (`dark` nonzero). */
struct Focal_FluidGlassGroup Focal_FluidGlassGroup_init(
    struct Focal_FluidGlassGroupStyle style, int dark);
/* Return the default light-theme group style. */
struct Focal_FluidGlassGroupStyle Focal_FluidGlassGroupStyle_defaults(void);

/* Compare `size` bytes in `before` and `after`; call `each(context, offset)`
 * once per differing byte offset and return the number reported. Null
 * `before` reports every offset. */
typedef void (*Focal_FluidSettingsEach)(void *context, unsigned int offset);
unsigned int Focal_FluidSettings_changed(const void *before, const void *after,
                                         unsigned int size,
                                         Focal_FluidSettingsEach each,
                                         void *context);
/* Compare `size` bytes at `a` and `b`; return nonzero when equal. */
int Focal_FluidSettings_same(const void *a, const void *b, unsigned int size);

/* Press feedback algorithm from Fluid Kit's `blur/interaction.ts`: highlight,
 * swell, and stretch behavior for one element. */

#define FOCAL_FLUID_PRESS_TOUCH_DELAY_MS 70u
#define FOCAL_FLUID_PRESS_TAP_FLASH_MS 120u
#define FOCAL_FLUID_PRESS_SLOP 32.0f
#define FOCAL_FLUID_PRESS_MAX_OFFSET 10.0f
#define FOCAL_FLUID_PRESS_SOFTNESS 48.0f
#define FOCAL_FLUID_PRESS_MAX_STRETCH 0.12f
#define FOCAL_FLUID_PRESS_REFERENCE_SIZE 72.0f
#define FOCAL_FLUID_PRESS_MIN_GIVE 0.3f
#define FOCAL_FLUID_PRESS_MAX_GIVE 1.4f
#define FOCAL_FLUID_PRESS_MIN_SWELL_GIVE 0.15f
#define FOCAL_FLUID_PRESS_MAX_SWELL_GIVE 2.2f
#define FOCAL_FLUID_PRESS_LIGHT_REACH 1.1f
#define FOCAL_FLUID_PRESS_MIN_LIGHT_REACH 48.0f
#define FOCAL_FLUID_PRESS_MAX_LIGHT_REACH 220.0f
/* Intervals between radial highlight stops, above a uniform wash. */
#define FOCAL_FLUID_PRESS_LIGHT_RINGS 10u
#define FOCAL_FLUID_PRESS_LIGHT_WASH 0.25f

/* Group surface sampling and margin parameters from `blur/group.ts`. */
#define FOCAL_FLUID_GROUP_MERGE 18.0f
#define FOCAL_FLUID_GROUP_STEP 2.0f
#define FOCAL_FLUID_GROUP_MOVING_STEP 3.0f
#define FOCAL_FLUID_GROUP_BLOCK 4u
#define FOCAL_FLUID_GROUP_MARGIN 12.0f
#define FOCAL_FLUID_GROUP_SLACK 48.0f
#define FOCAL_FLUID_GROUP_GLOW_BOTTOM 0.6f
#define FOCAL_FLUID_GROUP_LUT 256u
#define FOCAL_FLUID_GROUP_MELT_REACH 2.0f

/* A volume's sample grid: (x0 + i * step, y0 + j * step). */
struct Focal_FluidGrid {
    float x0, y0, step;
    unsigned int cols, rows;
};

/* Fill `out` with `(1 - t)^p` for `t` from 0 through 1. Caller provides
 * `FOCAL_FLUID_GROUP_LUT + 1` floats. */
void Focal_FluidGroup_falloff(float p, float *out);

/* Spring presets for press feedback. */
struct Focal_FluidPressStyle {
    struct Focal_FluidSpring follow, settle, swell_spring, light_in, light_out;
};
struct Focal_FluidPressStyle Focal_FluidPressStyle_defaults(void);

/* Element center and dimensions in screen pixels, before press offset/scale.
 * Local layout dimensions are in pixels; zero falls back to screen size. */
struct Focal_FluidPressBox {
    float cx, cy, width, height;
    /* Local layout size before ancestor transforms. Zero uses the corresponding screen size. */
    float layout_width, layout_height;
};

/* Per-frame press transform. Position and reach are pixels; light position is
 * a percentage of the element dimensions; strength is 0..1. */
struct Focal_FluidPressTransform {
    float x, y;             /* pull toward the finger, px */
    float scale_x, scale_y; /* swell times stretch, area kept */
    float light_x, light_y; /* press point, percent of the element's box */
    float light_reach;      /* px */
    float light;            /* 0..1, the highlight's strength */
};

/* Mutable state for one press gesture. */
struct Focal_FluidPress {
    struct Focal_FluidPressBox box;
    struct Focal_FluidMotion follow, light, swell;
    struct Focal_FluidSpring settle;
    struct Focal_FluidPressStyle style;
    float start_x, start_y;
    float light_x, light_y;
    float light_reach, max_offset;
    float grow;
    unsigned char stretch_axis;
    unsigned char light_on, swell_on, stretch_on;
    unsigned char reduced_motion;
    unsigned char shown, inside, moving;
};

/* Derive press strength, reach, size ratio, and spring weighting from a box
 * whose dimensions are in pixels. `box` is borrowed for the call. */
float Focal_FluidPress_give(const struct Focal_FluidPressBox *box);
float Focal_FluidPress_swellGive(const struct Focal_FluidPressBox *box);
float Focal_FluidPress_lightReach(const struct Focal_FluidPressBox *box);
float Focal_FluidPress_sizeRatio(const struct Focal_FluidPressBox *box);
struct Focal_FluidSpring Focal_FluidPress_weigh(struct Focal_FluidSpring spring,
                                                 float give);

/* Calculate rubberband pull and x/y stretch scales that preserve area. */
float Focal_FluidPress_rubber(float d, float max);
void Focal_FluidPress_stretchScale(float x, float y, float *scale_x,
                                   float *scale_y);

/* The owned layer whose animations the press's springs are: its channels 0
 * to 3. Attach before `begin`. */
void Focal_FluidPress_attach(struct Focal_FluidPress *press, uint32_t layer_id);

/* Begin at screen coordinates `x`, `y` (pixels), using monotonic `now_ms`.
 * Zero-initialize state before first use. Return nonzero for a zero-size box.
 * `box` and `variants` are borrowed for the call. */
int Focal_FluidPress_begin(struct Focal_FluidPress *press,
                           const struct Focal_FluidPressBox *box,
                           const struct Focal_FluidGlassVariants *variants,
                           float x, float y, int touch, double now_ms);
/* Update from screen coordinates `x`, `y` (pixels) and monotonic `now_ms`. */
void Focal_FluidPress_move(struct Focal_FluidPress *press, float x, float y,
                           double now_ms);
/* Show the pressed state at monotonic `now_ms`. */
void Focal_FluidPress_show(struct Focal_FluidPress *press, double now_ms);
/* Release at `cancelled`: ends the pull, fades the light, and reports whether
 * a click there still activates (`!cancelled && inside`). */
int Focal_FluidPress_end(struct Focal_FluidPress *press, int cancelled,
                         double now_ms);
/* Read the springs as the frame presented at `now_ms` (milliseconds) will
 * show them. Return nonzero while moving; write the transform to
 * caller-owned `out`. */
int Focal_FluidPress_follow(struct Focal_FluidPress *press, double now_ms,
                            struct Focal_FluidPressTransform *out);

/* Disable swell and stretch while retaining highlight. Set before `begin`. */
void Focal_FluidPress_setReducedMotion(struct Focal_FluidPress *press, int reduced);
#endif
