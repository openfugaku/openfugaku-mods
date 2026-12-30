#include "focal_effects_layout.h"
#include "../fluid_kit_internal.h"
#include "GlassInternal.h"
#include "Material.h"
#include <string.h>
#include "focal_gesture.h"

#include "../core/FluidMath.h"
#include "../core/GlassVolume.h"

/* Fluid Kit's Liquid Blur material (liquid-blur.css) drawn with Focal's
 * shapes. Upstream paints one element with four background gradients and four
 * box shadows. Focal draws the material as a fill, slices for the gradients,
 * and a whole-pixel border for the edge:
 *
 *   1. backdrop and fill: sample the painted scene where supported, then
 *      apply the resolved material at its calibrated opacity.
 *   2. edges: the top and bottom rows, the light caught inside each rim, and
 *      the rim itself, each a stack of slices that follow the glass's corners.
 *   3. edge: the dark hairline just outside, the element's border.
 *
 * The slices attach to the edge of the pane. The drop shadow is the caller's:
 * FOCAL_DROP_SHADOW around a glass adds it. */

/* The material of the glass being laid out, innermost last: open and close are
 * one element's body, and a glass may hold another. */
#define GLASS_NESTING 8u
static struct glass_pane {
    struct Focal_FluidGlassLook look;
    Clay_CornerRadius corners;
    Clay_Color ink;
    float quality;
    unsigned short width;
    unsigned char layer, flat;
} glass_panes[GLASS_NESTING];
static unsigned int glass_depth;

/* Upstream's blur/interaction.ts keeps each pane's feedback springs with
 * that element. Here the state belongs to the pane's retained layer. */
struct glass_press {
    uint32_t id, group_id;
    struct Focal_FluidPress press;
    struct Focal_FluidPressTransform placed;
    struct Focal_FluidGlassVariants variants;
    struct Focal_FluidPressBox box;
    /* The highlight's concentric rings share a position and opacity. */
    uint32_t light_id, wash_id;
};

static unsigned int disabled_glass_effects(void)
{
    return Focal__FluidGlass_material().disabled_glass_effects;
}

float Focal__FluidGlass_quality(void)
{
    return Focal_Material_glassQuality(Focal__FluidGlass_material());
}

void Focal__FluidGlass_filterLook(struct Focal_FluidGlassLook *look)
{
    unsigned int disabled = disabled_glass_effects();
    const unsigned int preferences = Focal_accessibility();
    if (preferences & FOCAL_FORCED_COLORS) {
        *look = (struct Focal_FluidGlassLook){
            .shade_color = Focal_accessibilityColor(FOCAL_ACCESSIBILITY_TEXT),
            .edge = 1, .hair = 1, .saturate = 1,
        };
        return;
    }
    if (preferences & FOCAL_REDUCED_TRANSPARENCY)
        disabled |= FOCAL_GLASS_TRANSLUCENCY | FOCAL_GLASS_BACKDROP;
    if (preferences & FOCAL_INCREASED_CONTRAST) {
        disabled |= FOCAL_GLASS_TRANSLUCENCY;
        look->edge = 0.6f;
    }
    if (disabled & FOCAL_GLASS_TRANSLUCENCY) look->fill.a = 255;
    if (disabled & FOCAL_GLASS_GLINT)
        look->rim_top = look->rim_bottom = look->glow = 0;
    if (disabled & FOCAL_GLASS_VOLUME)
        look->ends = look->rows = 0;
    if (disabled & FOCAL_GLASS_BACKDROP) {
        look->blur = 0;
        look->saturate = 1;
        look->refraction = 0;
    }
}

/* The upstream radial stops, outside to center. A ring adds just enough
 * alpha over the preceding shade to reach the midpoint of its interval. */
static void glass_pressRings(Clay_Color color, float strength)
{
    static const float stops[FOCAL_FLUID_PRESS_LIGHT_RINGS + 1] = {
        0, 0.015f, 0.046f, 0.100f, 0.189f, 0.317f, 0.481f, 0.663f, 0.833f, 0.956f, 1,
    };
    const float light_size = 2.0f * FOCAL_FLUID_PRESS_MIN_LIGHT_REACH;
    strength = fluid_min(1, strength) * color.a / 255.0f;
    color.a = 255;
    float previous = strength * FOCAL_FLUID_PRESS_LIGHT_WASH;
    for (unsigned int ring = 0; ring < FOCAL_FLUID_PRESS_LIGHT_RINGS; ++ring) {
        const float sample = 0.5f * (stops[ring] + stops[ring + 1]);
        const float target = strength * (FOCAL_FLUID_PRESS_LIGHT_WASH +
                                         (1 - FOCAL_FLUID_PRESS_LIGHT_WASH) * sample);
        const float alpha = (target - previous) / (1 - previous);
        const float diameter = light_size * (1 - (float)ring / FOCAL_FLUID_PRESS_LIGHT_RINGS);
        const float inset = (light_size - diameter) * 0.5f;
        CLAY(FOCAL_IDI("ring", ring), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(diameter), CLAY_SIZING_FIXED(diameter)}},
            .backgroundColor = Focal_Fluid_withAlpha(color, alpha),
            .cornerRadius = CLAY_CORNER_RADIUS(diameter * 0.5f),
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {inset, inset}},
        }) {}
        previous = target;
    }
}

static int glass_pressBox(struct glass_press *record)
{
    Clay_BoundingBox bounds;
    if (!Focal_Layer_bounds(record->id, &bounds)) return 0;
    record->box = (struct Focal_FluidPressBox){
        bounds.x + bounds.width * 0.5f, bounds.y + bounds.height * 0.5f,
        record->placed.scale_x > 0 ? bounds.width / record->placed.scale_x : bounds.width,
        record->placed.scale_y > 0 ? bounds.height / record->placed.scale_y : bounds.height,
    };
    if (!Focal_Layer_boundsIn(record->id, record->id, &bounds) ||
        bounds.width <= 0 || bounds.height <= 0) return 0;
    record->box.layout_width = bounds.width;
    record->box.layout_height = bounds.height;
    if (record->placed.x || record->placed.y) {
        record->box.cx -= record->placed.x * record->box.width / bounds.width;
        record->box.cy -= record->placed.y * record->box.height / bounds.height;
    }
    return 1;
}

static int glass_pressKey(void *context, uint16_t layer, const struct Focal_Event *event)
{
    struct glass_press *record = context;
    if (event->kind == FOCAL_ACTIVATE_DOWN) {
        if (event->element != record->id || !glass_pressBox(record)) return 0;
        Focal_Gesture_cancel();
        if (Focal_FluidPress_begin(&record->press, &record->box, &record->variants,
                                  record->box.cx, record->box.cy, 0, event->time_ms) < 0) return 0;
    } else if (event->kind == FOCAL_ACTIVATE_UP) {
        Focal_FluidPress_end(&record->press, 0, event->time_ms);
    } else {
        return 0;
    }
    Focal_setNeedsPlace(layer);
    return 1;
}

/* Observe a press without competing with the control's action. */
static int glass_pressPointer(void *context, const struct Focal_Gesture *gesture)
{
    struct glass_press *record = context;
    struct Focal_FluidPress *press = record ? &record->press : 0;
    if (!press) return 0;
    switch (gesture->phase) {
    case FOCAL_GESTURE_SHOULD_RECEIVE:
        return glass_pressBox(record);
    case FOCAL_GESTURE_PRESSED:
        (void)Focal_dispatchCurrent(&(struct Focal_Event){
            .kind = FOCAL_ACTIVATE_UP, .time_ms = gesture->time_ms,
        });
        if (Focal_FluidPress_begin(press, &record->box, &record->variants,
                                  gesture->start_x, gesture->start_y, 1, gesture->time_ms) < 0)
            return 0;
        Focal_FluidPress_move(press, gesture->x, gesture->y, gesture->time_ms);
        Focal_FluidPress_show(press, gesture->time_ms);
        break;
    case FOCAL_GESTURE_CHANGED:
        Focal_FluidPress_move(press, gesture->x, gesture->y, gesture->time_ms);
        break;
    case FOCAL_GESTURE_UNPRESSED:
        Focal_FluidPress_end(press, 0, gesture->time_ms);
        break;
    default:
        return 0;
    }
    Focal_setNeedsPlace(Focal_Layer_index(gesture->attached));
    return 1;
}

/* Placement: the press's springs move and scale the glass as the frame
 * being prepared shows them, as the stylesheet's transition would in the
 * page. It runs again while they move. */
static int glass_pressPlace(void *context, uint16_t layer, double now_ms)
{
    struct glass_press *record = context;
    struct Focal_FluidPressTransform transform;
    struct Focal_FluidPress *press = record ? &record->press : 0;
    int moving;
    if (!press) return 0;
    moving = Focal_FluidPress_follow(press, now_ms, &transform);
    Focal_setLayerScale(layer, transform.scale_x, transform.scale_y);
    Focal_setLayerPosition(layer, transform.x, transform.y);
    if (record->group_id && (record->placed.x != transform.x || record->placed.y != transform.y ||
        record->placed.scale_x != transform.scale_x || record->placed.scale_y != transform.scale_y)) {
        const uint16_t owner = Focal_Layer_index(record->group_id);
        if (owner != FOCAL_LAYER_NONE) Focal_setNeedsPlace(owner);
    }
    record->placed = transform;
    /* The highlight floats with the material's own press: its center follows
     * the light's point in the box, and each ring's alpha is the light's
     * strength times the ring's own falloff. */
    const uint16_t light = record->light_id ? Focal_Layer_index(record->light_id) : FOCAL_LAYER_NONE;
    if (light != FOCAL_LAYER_NONE) {
        const float half = FOCAL_FLUID_PRESS_MIN_LIGHT_REACH;
        if (transform.light_reach > 0) {
            const float scale = transform.light_reach * record->variants.highlight_size / half;
            Focal_setLayerScale(light, scale, scale);
        }
        Focal_setLayerPosition(light,
            transform.light_x * 0.01f * press->box.layout_width - half,
            transform.light_y * 0.01f * press->box.layout_height - half);
        const uint16_t wash = Focal_Layer_index(record->wash_id);
        if (wash != FOCAL_LAYER_NONE) Focal_setLayerOpacity(wash, transform.light);
    }
    if (moving) Focal_setNeedsPlaceNextFrame(layer);
    return 0;
}

/* The stylesheet's .lb: a capsule unless a radius is given. */
static float glass_radius(unsigned short radius, unsigned short width,
                          unsigned short height)
{
    const float requested = radius ? radius : FOCAL_FLUID_GLASS_CAPSULE;
    const unsigned short limit = width && (!height || width < height) ? width : height;
    /* A fit dimension is resolved by layout. Keep the requested corners
     * until the renderer has the measured box. */
    return limit && requested > limit * 0.5f ? limit * 0.5f : requested;
}

/* Dark and tinted panes both default to white text in the upstream material. */
static Clay_Color glass_text(int white)
{
    return white ? (Clay_Color){255, 255, 255, 255} : (Clay_Color){0, 0, 0, 255};
}

/* The stylesheet's shade curve, (1 - t)^p with p = 2 + shade-focus * 4. */
static float glass_falloff(float alpha, float focus, float t)
{
    float result = 1.0f;
    int n = (int)(focus + 0.5f);
    while (n-- > 0) result *= 1.0f - t;
    return alpha * result;
}

/* A color at `alpha`, as the renderer's byte-valued alpha. */
static Clay_Color glass_alpha(Clay_Color color, float alpha)
{
    if (alpha > 1.0f) alpha = 1.0f;
    if (alpha < 0.0f) alpha = 0.0f;
    color.a = alpha * 255.0f;
    return color;
}

/* How far a rounded corner's outline is inset `depth` pixels in from the box's
 * side: r - sqrt(r^2 - (r - depth)^2), and 0 past the curve. A capsule's top
 * and bottom are lenses, so a strip that filled the width would paint square
 * corners over the glass's own curve. */
static float glass_curve_inset(float radius, float depth)
{
    float rest;
    if (radius <= 0.0f || depth <= 0.0f) return 0.0f;
    if (depth >= radius) return 0.0f;
    rest = radius - depth;
    return radius - fluid_sqrt(radius * radius - rest * rest);
}

/* Sample the contour through the center of the band, like a raster scanline. */
static void glass_slice(const char *label, unsigned int index, int vertical,
                        float left, float right, float depth, float height,
                        Clay_Color color)
{
    if (color.a <= 0.0f || height <= 0.0f) return;
    const float middle = depth + height * 0.5f;
    /* Narrow at the Clay padding fields. GCC 4.6 cannot move a VFP
     * conversion result directly into a halfword register here. */
    const unsigned int start = (unsigned int)(glass_curve_inset(left, middle) + 0.5f);
    const unsigned int end = left == right ? start :
        (unsigned int)(glass_curve_inset(right, middle) + 0.5f);
    Clay__OpenElementWithId(Focal_idIndexed(Focal_scopeID(), Focal_Fluid_text(label),
                                            index));
    Clay__ConfigureOpenElement((Clay_ElementDeclaration){
        .layout = {
            .sizing = vertical ? (Clay_Sizing){CLAY_SIZING_FIXED(height), CLAY_SIZING_GROW(0)} :
                                 (Clay_Sizing){CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(height)},
            .padding = vertical ? (Clay_Padding){0, 0, start, end} : (Clay_Padding){start, end, 0, 0},
        },
    });
    Clay__OpenElementWithId(Focal_idIndexed(Focal_scopeID(), Focal_Fluid_text(label),
                                            index + 0x100u));
    Clay__ConfigureOpenElement((Clay_ElementDeclaration){
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
        .backgroundColor = color,
    });
    Clay__CloseElement();
    Clay__CloseElement();
}

/* Trace the first point of the rounded outline through the hairline. A
 * rectangle inset at the midpoint leaves a square cap on both ends. */
static void glass_rim(float width, float left, float right, float hair, int top, Clay_Color color)
{
    if (color.a <= 0) return;
    const char *label = top ? "rim-top" : "rim-bottom";
    if (!width || (!left && !right)) {
        glass_slice(label, 0, 0, left, right, 0, hair, color);
        return;
    }
    enum { steps = 4 };
    struct Focal_EffectsMeshVertex vertices[2 * (steps + 1)];
    uint16_t indices[6 * steps];
    for (int i = 0; i <= steps; ++i) {
        const float t = (float)i / steps;
        const float depth = t * t * hair;
        const float y = top ? depth : hair - depth;
        const float x0 = depth ? glass_curve_inset(left, depth) : left;
        const float x1 = width - (depth ? glass_curve_inset(right, depth) : right);
        vertices[2*i] = (struct Focal_EffectsMeshVertex){x0, y, color.r, color.g, color.b, color.a};
        vertices[2*i+1] = vertices[2*i];
        vertices[2*i+1].x = x1;
        if (i < steps) {
            const uint16_t first = 2*i;
            const uint16_t quad[] = {first, first+1, first+2, first+2, first+1, first+3};
            memcpy(indices + 6*i, quad, sizeof quad);
        }
    }
    Clay__OpenElementWithId(Focal_idIndexed(Focal_scopeID(), Focal_Fluid_text(label), 0));
    Clay__ConfigureOpenElement((Clay_ElementDeclaration){
        .layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIXED(hair)}},
        .custom = {.customData = Focal_Effects_mesh(vertices, 2*(steps+1), indices, 6*steps, 0)},
    });
    Clay__CloseElement();
}

/* The upstream ends gradient runs horizontally across the rounded pane. */
static void glass_end(const struct Focal_FluidGlassLook *look, Clay_CornerRadius corners,
                      float width, float quality, int right)
{
    if (look->ends <= 0 || look->reach <= 0) return;
    const float reach = width > 0 ? fluid_min(width * 0.5f, look->reach) : look->reach;
    const unsigned int bands = 3 + (unsigned int)((FOCAL_FLUID_GLASS_SHADE_STOPS - 3) * quality + 0.5f);
    const float slice = reach / bands;
    const Clay_FloatingAttachPointType anchor = right ? CLAY_ATTACH_POINT_RIGHT_TOP : CLAY_ATTACH_POINT_LEFT_TOP;
    Clay__OpenElementWithId(right ? FOCAL_ID("edge-right") : FOCAL_ID("edge-left"));
    Clay__ConfigureOpenElement((Clay_ElementDeclaration){
        .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_GROW(0)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .attachPoints = {.element = anchor, .parent = anchor},
            .clipTo = CLAY_CLIP_TO_ATTACHED_PARENT,
            .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH},
    });
    for (unsigned int i = 0; i < bands; ++i) {
        const unsigned int band = right ? bands - 1 - i : i;
        const float depth = band * slice;
        const float alpha = glass_falloff(look->ends, look->focus, (depth + slice * 0.5f) / look->reach);
        glass_slice(right ? "end-right" : "end-left", band, 1,
                    right ? corners.topRight : corners.topLeft,
                    right ? corners.bottomRight : corners.bottomLeft,
                    depth, slice, glass_alpha(look->shade_color, alpha));
    }
    Clay__CloseElement();
}

/* The material's top or bottom edge: the light caught just inside the rim (a
 * fade over `glow_size`), the shade that follows the rim, and the rim hairline.
 * The floating stacks follow the pane's bounds when effects or quality change. */
static void glass_edge(const struct Focal_FluidGlassLook *look, Clay_CornerRadius corners,
                       float quality, float width, int top)
{
    const float rim = (top ? look->rim_top : look->rim_bottom) *
        look->depth_scale;
    const float glow = look->glow * look->depth_scale * (top ? 1.0f : 0.6f);
    const float shade_reach = look->rows > 0 ? look->rows_reach : 0;
    const float glow_reach = glow > 0 ? look->glow_size : 0;
    const float reach = fluid_max(shade_reach, glow_reach);
    if (reach <= 0 && rim <= 0) return;
    const unsigned int stops = FOCAL_FLUID_GLASS_SHADE_STOPS;
    const float slice = reach / stops;
    const float left = top ? corners.topLeft : corners.bottomLeft;
    const float right = top ? corners.topRight : corners.bottomRight;
    Clay_Color colors[FOCAL_FLUID_GLASS_SHADE_STOPS];
    unsigned int count = 0;
    for (unsigned int i = 0; reach > 0 && i < stops; ++i) {
        const float depth = (i + 0.5f) * slice;
        const float shade = depth < shade_reach
            ? glass_falloff(look->rows, look->focus, depth / shade_reach) : 0;
        const float light = depth < glow_reach ? glow * (1 - depth / glow_reach) : 0;
        colors[i] = Focal_FluidGlassVolume_composite(look, (Clay_Color){0}, shade, light);
        if (colors[i].a > 0) count = i + 1;
    }
    const unsigned int budget = 3 + (unsigned int)((stops - 3) * quality + 0.5f);
    const unsigned int bands = count < budget ? count : budget;
    const Clay_FloatingAttachPointType anchor = top ? CLAY_ATTACH_POINT_LEFT_TOP :
        CLAY_ATTACH_POINT_LEFT_BOTTOM;
    Clay__OpenElementWithId(top ? FOCAL_ID("edge-top") : FOCAL_ID("edge-bottom"));
    Clay__ConfigureOpenElement((Clay_ElementDeclaration){
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
            .attachPoints = {.element = anchor, .parent = anchor},
            .clipTo = CLAY_CLIP_TO_ATTACHED_PARENT,
            .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH},
    });
    if (top) glass_rim(width, left, right, look->hair, 1,
                         glass_alpha(look->shine_color, rim));
    for (unsigned int i = 0; i < bands; ++i) {
        /* The bottom stack runs outward: the farthest slice first, so the
         * stack ends with the rim against the glass's bottom edge. */
        const unsigned int band = top ? i : bands - 1 - i;
        const unsigned int from = band * count / bands, to = (band + 1) * count / bands;
        glass_slice(top ? "row-top" : "row-bottom", from, 0, left, right, from * slice + (rim > 0 ? look->hair : 0),
                    (to - from) * slice, colors[(from + to - 1) / 2]);
    }
    if (!top) glass_rim(width, left, right, look->hair, 0,
                          glass_alpha(look->shine_color, rim));
    Clay__CloseElement();
}

void Focal_FluidGlass_open(struct Focal_FluidGlassProps props)
{
    struct Focal_FluidGlassLook *look;
    /* Zeroed: these are filled in piecewise below, and a C initializer would
     * leave the remaining fields from the stack. A garbage `.betweenChildren`
     * draws a full-height divider through the glass. */
    Clay_LayoutConfig layout = {0};
    Clay_BorderElementConfig border = {0};
    struct Focal_Material flat_material = {0};
    const int flat = Focal__FluidGlass_isFlat() &&
        !(Focal_accessibility() & FOCAL_FORCED_COLORS);
    float radius;
    unsigned int hair;
    if (glass_depth >= GLASS_NESTING) return;
    struct glass_pane *pane = &glass_panes[glass_depth++];
    look = &pane->look;
    if (flat) *look = (struct Focal_FluidGlassLook){0};
    else {
        if (props.resolved_look) *look = *props.resolved_look;
        else Focal_FluidGlassVariants_resolve(&props.variants, props.dark, look);
        Focal__FluidGlass_filterLook(look);
    }
    layout.sizing.width = props.width ? CLAY_SIZING_FIXED(props.width) :
                                        CLAY_SIZING_FIT(0);
    layout.sizing.height = props.height ? CLAY_SIZING_FIXED(props.height) :
                                          CLAY_SIZING_FIT(0);
    radius = glass_radius(props.radius, props.width, props.height);
    Clay_CornerRadius corners = CLAY_CORNER_RADIUS(radius);
    if (props.has_corners) {
        corners = Focal__Fluid_cornerRadius(Focal_FluidRadii_fit(props.corners,
            props.width ? props.width : UINT16_MAX, props.height ? props.height : UINT16_MAX));
    }
    if (flat) {
        flat_material = Focal_Material_surface(Focal__FluidGlass_material(), FOCAL_SURFACE_CHIP);
        corners = (Clay_CornerRadius){0};
        pane->ink = flat_material.ink.a > 0 ?
            flat_material.ink : (Focal_theme() ? Focal_theme()->text : glass_text(1));
    } else {
        pane->ink = glass_text(props.dark || props.variants.tint);
    }
    pane->corners = corners;
    pane->flat = flat;
    const float quality = Focal__FluidGlass_quality();
    pane->quality = quality;
    pane->width = props.width;
    border.color = Focal_Fluid_withAlpha(look->shade_color, look->edge);
    /* Keep layout in points while the renderer resolves the default hairline. */
    const int pixel_border = !flat && look->hair == 1 && !(Focal_accessibility() & FOCAL_FORCED_COLORS);
#ifdef __EMSCRIPTEN__
    if (pixel_border) {
        double density = Focal_displayDensity();
        look->hair = density >= 2.5 ? 0.34f : density >= 1.5 ? 0.5f : 1.0f;
    }
#endif
    hair = (unsigned int)(look->hair + 0.5f);
    if (hair < 1u) hair = 1u;
    border.width.left = border.width.right = border.width.top =
        border.width.bottom = hair;
    if (flat) border = flat_material.edge;
    /* The padding and alignment are the content's, in a box of its own: the
     * edge stacks hug the glass's box, and a padding on the glass would push
     * them inside it. */
    layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
    const int presses = Focal_FluidGlassVariants_presses(&props.variants);
    const Clay_ElementId id = FOCAL_ID("glass");
    const uint32_t group = flat ? 0 :
        Focal__FluidGlassGroup_pane(id.id, glass_depth - 1, corners.topLeft, look);
    if (group) {
        look->fill.a = border.color.a = look->depth_scale = 0;
        look->rows = look->glow = 0;
    }
    void *backdrop = !flat && !group && look->fill.a < 255 && (look->blur > 0 || look->saturate != 1 || look->refraction > 0)
        ? Focal_Effects_backdrop(look->fill, corners, look->blur, look->saturate, quality, look->refraction, look->thumb_refraction) : NULL;
    pane->layer = group || presses;
    if (pane->layer)
        Focal_LayerLayout_openInline(id);
    else
        Clay__OpenElementWithId(id);
    Clay__ConfigureOpenElement((Clay_ElementDeclaration){
        .layer = pane->layer,
        .layout = layout,
        .backgroundColor = flat ? (flat_material.gradient ? (Clay_Color){0} : flat_material.fill) :
            backdrop ? (Clay_Color){0} : look->fill,
        .custom = {.customData = flat ? Focal_LayerLayout_gradient(flat_material.gradient) : backdrop},
        .cornerRadius = corners,
        .border = border,
        .userData = pixel_border ? &Focal_LayerLayout_pixelBorder : NULL,
        .clip = {.horizontal = true, .vertical = true},
        .interactive = props.touchable || presses,
        .focusable = presses && !props.pointer_only,
    });
    if (flat) Focal_Material_lines(flat_material, 0);
    else {
        glass_end(look, corners, props.width, quality, 0);
        glass_end(look, corners, props.width, quality, 1);
        glass_edge(look, corners, quality, props.width, 1);
    }
    if (presses) FOCAL_COMPONENT(FluidGlassPress) {
        struct glass_press *record = FOCAL_STATE(struct glass_press);
        if (record) {
            const int draw_light = !flat && look->shine_color.a > 0 && look->press_alpha > 0;
            record->id = id.id;
            Focal_FluidPress_attach(&record->press, id.id);
            record->variants = Focal_FluidGlassVariants_given(&props.variants);
            if (!draw_light) {
                struct Focal_FluidGlassVariants *variants = &record->variants;
                if (variants->interactive) {
                    variants->swell = 1;
                    if (!variants->stretch) variants->stretch = FOCAL_FLUID_STRETCH_BOTH;
                }
                variants->highlight = variants->interactive = 0;
            }
            record->group_id = group;
            Focal_FluidPress_setReducedMotion(&record->press,
                props.reduced_motion || (Focal_accessibility() & FOCAL_REDUCED_MOTION));
            record->light_id = 0;
            if (draw_light && (record->variants.highlight || record->variants.interactive)) {
                const float light_size = 2.0f * FOCAL_FLUID_PRESS_MIN_LIGHT_REACH;
                const Clay_ElementId wash = FOCAL_ID("glass wash");
                const Clay_ElementId light = FOCAL_ID("glass light");
                record->wash_id = wash.id;
                record->light_id = light.id;
                FOCAL_LAYER(wash,
                    .layout = {.sizing = {CLAY_SIZING_PERCENT(1), CLAY_SIZING_PERCENT(1)}},
                    .backgroundColor = Focal_Fluid_withAlpha(look->shine_color,
                        look->press_alpha * FOCAL_FLUID_PRESS_LIGHT_WASH),
                    .cornerRadius = corners,
                    .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                                 .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH}) {
                    FOCAL_LAYER(light,
                        .layout = {.sizing = {CLAY_SIZING_FIXED(light_size), CLAY_SIZING_FIXED(light_size)}},
                        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                                     .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH}) {
                        glass_pressRings(look->shine_color, look->press_alpha);
                    }
                }
            }
            (void)Focal_Gesture_attach(id.id, FOCAL_GESTURE_PRESS, 0,
                                       glass_pressPointer, record);
            Focal_own(id.id, props.pointer_only ? 0 : glass_pressKey, 0, glass_pressPlace, record);
        }
    }
    layout = (Clay_LayoutConfig){0};
    /* A fixed-height glass centers its content within the full pane. A
     * fitted glass takes its height from the content and padding. */
    layout.sizing = (Clay_Sizing){CLAY_SIZING_GROW(0),
        props.height ? CLAY_SIZING_GROW(0) : CLAY_SIZING_FIT(0)};
    layout.padding = props.padding;
    layout.childGap = props.gap;
    layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
    layout.childAlignment.x = CLAY_ALIGN_X_CENTER;
    layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
    Clay__OpenElementWithId(FOCAL_ID("glass-content"));
    Clay__ConfigureOpenElement((Clay_ElementDeclaration){.layout = layout});
}

void Focal_FluidGlass_close(void)
{
    if (glass_depth) {
        const struct glass_pane *pane = &glass_panes[--glass_depth];
        Clay__CloseElement();
        if (!pane->flat)
            glass_edge(&pane->look, pane->corners, pane->quality, pane->width, 0);
        Clay__CloseElement();
        if (pane->layer) Focal_LayerLayout_closeInline();
    } else {
        Clay__CloseElement();
    }
}

unsigned int Focal__FluidGlass_depth(void)
{
    return glass_depth;
}

/* The label sits centered in the glass its caller opened. */
void Focal_FluidGlassLabel(struct Focal_FluidGlassLabelProps props)
{
    FOCAL_COMPONENT(FluidGlassLabel) {
        const Clay_String text = Focal_Fluid_text(props.label);
        if (text.length) {
            CLAY_TEXT(text, CLAY_TEXT_CONFIG({
                .fontSize = props.size ? props.size : 17,
                .textColor = Focal_accessibility() & FOCAL_FORCED_COLORS ?
                    Focal_accessibilityColor(FOCAL_ACCESSIBILITY_TEXT) :
                    props.label_color.a > 0.0f ? props.label_color :
                    glass_depth ? glass_panes[glass_depth - 1].ink :
                    glass_text(props.glass.dark || props.glass.variants.tint),
                .wrapMode = CLAY_TEXT_WRAP_NONE}));
        }
    }
}

#if FOCAL_PREVIEWS
#include "../preview/fluid_preview.h"
#include "../preview/preview_slider.h"

struct variants_preview {
    struct Focal_Theme theme;
    struct fluid_preview_slider quality;
    unsigned char ready;
};

static int toggle_backdrop(void *context, const struct Focal_Gesture *gesture)
{
    struct variants_preview *preview = context;
    if (gesture->phase == FOCAL_GESTURE_SHOULD_RECEIVE) return 1;
    if (gesture->phase != FOCAL_GESTURE_RECOGNIZED) return 0;
    preview->theme.material.disabled_glass_effects ^= FOCAL_GLASS_BACKDROP;
    Focal_relayout(preview);
    return 1;
}

FOCAL_PREVIEW("Tinted, clear and plain glass", .component = "Fluid Glass", .photo = 1,
              .description = "Toggle the backdrop filter to compare the same material over sharp and frosted artwork.", .height = 420) {
    (void)props;
    FOCAL_COMPONENT(GlassVariantsPreview) {
        struct variants_preview *preview = FOCAL_STATE(struct variants_preview);
        if (!preview) return;
        if (!preview->ready) {
            preview->theme = sdk_preview_theme;
            preview->quality = (struct fluid_preview_slider){.value = 100, .maximum = 100};
            preview->ready = 1;
        }
        Focal_Material_setGlassQuality(&preview->theme.material, preview->quality.value / 100.0f);
        FOCAL_FLUID_PREVIEW_PHOTO_PAGE(.padding = {56, 56, 34, 34},
            .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                               .y = CLAY_ALIGN_Y_CENTER}) {
            FOCAL_THEME(&preview->theme) CLAY(FOCAL_ID("stack"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                           .layoutDirection = CLAY_TOP_TO_BOTTOM, .childGap = 16,
                           .padding = CLAY_PADDING_ALL(22)},
                .cornerRadius = CLAY_CORNER_RADIUS(20),
            }) {
                FOCAL_FLUID_GLASS("tinted", .width = 600, .height = 54,
                    .variants.tint = 1, .variants.tint_color = {10, 132, 255, 255},
                    .dark = 1) {
                    FOCAL_FLUID_GLASS_LABEL(.label = "TINTED");
                }
                FOCAL_FLUID_GLASS("clear", .width = 600, .height = 54,
                    .variants.clear = 1, .variants.transparency = 1.0f,
                    .dark = 1) {
                    FOCAL_FLUID_GLASS_LABEL(.label = "CLEAR");
                }
                FOCAL_FLUID_GLASS("plain", .width = 600, .height = 54,
                    .variants.opaque = 1, .dark = 1) {
                    FOCAL_FLUID_GLASS_LABEL(.label = "PLAIN");
                }
                /* Press and hold: the material draws toward the finger, swells a
                 * little and catches a light under it. */
                FOCAL_FLUID_GLASS("press", .width = 600, .height = 54,
                    .variants.interactive = 1, .dark = 1) {
                    FOCAL_FLUID_GLASS_LABEL(.label = "PRESS");
                }
                CLAY(FOCAL_ID("controls"), {
                    .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(36)}, .childGap = 22},
                }) {
                    const Clay_ElementId control = FOCAL_ID("backdrop toggle");
                    CLAY(control, {
                        .layout = {.sizing = {CLAY_SIZING_FIXED(148), CLAY_SIZING_FIXED(36)},
                            .childAlignment = {CLAY_ALIGN_X_CENTER, CLAY_ALIGN_Y_CENTER}},
                        .backgroundColor = {32, 35, 42, 235}, .cornerRadius = CLAY_CORNER_RADIUS(18),
                        .interactive = true,
                    }) {
                        CLAY_TEXT(preview->theme.material.disabled_glass_effects & FOCAL_GLASS_BACKDROP
                                  ? CLAY_STRING("Backdrop off") : CLAY_STRING("Backdrop on"),
                                  CLAY_TEXT_CONFIG({.fontSize = 16, .textColor = {220, 228, 243, 255}}));
                    }
                    Focal_Gesture_attach(control.id, FOCAL_GESTURE_TAP, 0, toggle_backdrop, preview);
                    fluid_preview_slider(&preview->quality, "Quality", "%", 110, (Clay_FloatingElementConfig){0});
                }
            }
        }
    }
}

#endif
