#include "focal_components.h"
#include "focal_layer_gl.h"
#include "focal_ui.h"

#define RGBA(r, g, b, a) {r, g, b, a}
#define WHITE(a) RGBA(255, 255, 255, a)
#define BLACK(a) RGBA(0, 0, 0, a)
#define GRAY(v) RGBA(v, v, v, 255)

enum material_color {
    COLOR_CLEAR,
    COLOR_BLACK_224_4,
    COLOR_WHITE_25_5,
    COLOR_WHITE_114_75,
    COLOR_WHITE,
    COLOR_BLACK,
    COLOR_WHITE_51,
    COLOR_YELLOW,
    COLOR_WHITE_140_25,
    COLOR_PURPLE,
    COLOR_CONFIRM_BLUE,
    COLOR_GRAY_58_58_60,
    COLOR_WHITE_127_5,
    COLOR_GRAY_28_28_30,
    COLOR_WHITE_102,
    COLOR_WHITE_61_2,
    COLOR_GRAY_30_30_32,
    COLOR_GRAY_62_62_66,
    COLOR_GRAY_50_50_53,
    COLOR_POPUP_CHECK,
    COLOR_GRAY_17,
    COLOR_GRAY_7,
    COLOR_GRAY_27,
    COLOR_GRAY_14,
    COLOR_GRAY_58,
    COLOR_GRAY_38,
    COLOR_GRAY_32,
    COLOR_GRAY_26,
    COLOR_GRAY_92_92_94,
    COLOR_GRAY_61_61_63,
    COLOR_RED_216_58_64,
    COLOR_RED_169_29_35,
    COLOR_GRAY_20,
    COLOR_GRAY_5,
    COLOR_GRAY_74,
    COLOR_GRAY_51,
    COLOR_GRAY_44,
    COLOR_GRAY_30,
    COLOR_GRAY_6,
    COLOR_GRAY_18,
    COLOR_RED_229_51_58,
    COLOR_GRAY_76_76_78,
    COLOR_RED_212_40_47,
    COLOR_RED_192_43_49,
    COLOR_BLACK_209,
    COLOR_GRAY_28,
    COLOR_GRAY_12,
    COLOR_WHITE_30_6,
    COLOR_BLACK_178_5,
    COLOR_BLACK_204,
    COLOR_WHITE_23,
    COLOR_GRAY_62,
    COLOR_WHITE_56,
    COLOR_GRAY_37,
    COLOR_BLACK_230,
    COLOR_GRAY_48,
    COLOR_GRAY_44_44_46,
    COLOR_BLACK_234_6,
    COLOR_ORANGE,
};

static const Clay_Color material_colors[] = {
    [COLOR_CLEAR] = RGBA(0, 0, 0, 0),
    [COLOR_BLACK_224_4] = BLACK(224.4f),
    [COLOR_WHITE_25_5] = WHITE(25.5f),
    [COLOR_WHITE_114_75] = WHITE(114.75f),
    [COLOR_WHITE] = WHITE(255),
    [COLOR_BLACK] = BLACK(255),
    [COLOR_WHITE_51] = WHITE(51),
    [COLOR_YELLOW] = RGBA(255, 214, 10, 255),
    [COLOR_WHITE_140_25] = WHITE(140.25f),
    [COLOR_PURPLE] = RGBA(176, 108, 255, 255),
    [COLOR_CONFIRM_BLUE] = RGBA(31, 124, 255, 255),
    [COLOR_GRAY_58_58_60] = RGBA(58, 58, 60, 255),
    [COLOR_WHITE_127_5] = WHITE(127.5f),
    [COLOR_GRAY_28_28_30] = RGBA(28, 28, 30, 255),
    [COLOR_WHITE_102] = WHITE(102),
    [COLOR_WHITE_61_2] = WHITE(61.2f),
    [COLOR_GRAY_30_30_32] = RGBA(30, 30, 32, 255),
    [COLOR_GRAY_62_62_66] = RGBA(62, 62, 66, 255),
    [COLOR_GRAY_50_50_53] = RGBA(50, 50, 53, 255),
    [COLOR_POPUP_CHECK] = RGBA(42, 127, 255, 255),
    [COLOR_GRAY_17] = GRAY(17),
    [COLOR_GRAY_7] = GRAY(7),
    [COLOR_GRAY_27] = GRAY(27),
    [COLOR_GRAY_14] = GRAY(14),
    [COLOR_GRAY_58] = GRAY(58),
    [COLOR_GRAY_38] = GRAY(38),
    [COLOR_GRAY_32] = GRAY(32),
    [COLOR_GRAY_26] = GRAY(26),
    [COLOR_GRAY_92_92_94] = RGBA(92, 92, 94, 255),
    [COLOR_GRAY_61_61_63] = RGBA(61, 61, 63, 255),
    [COLOR_RED_216_58_64] = RGBA(216, 58, 64, 255),
    [COLOR_RED_169_29_35] = RGBA(169, 29, 35, 255),
    [COLOR_GRAY_20] = GRAY(20),
    [COLOR_GRAY_5] = GRAY(5),
    [COLOR_GRAY_74] = GRAY(74),
    [COLOR_GRAY_51] = GRAY(51),
    [COLOR_GRAY_44] = GRAY(44),
    [COLOR_GRAY_30] = GRAY(30),
    [COLOR_GRAY_6] = GRAY(6),
    [COLOR_GRAY_18] = GRAY(18),
    [COLOR_RED_229_51_58] = RGBA(229, 51, 58, 255),
    [COLOR_GRAY_76_76_78] = RGBA(76, 76, 78, 255),
    [COLOR_RED_212_40_47] = RGBA(212, 40, 47, 255),
    [COLOR_RED_192_43_49] = RGBA(192, 43, 49, 255),
    [COLOR_BLACK_209] = BLACK(209),
    [COLOR_GRAY_28] = GRAY(28),
    [COLOR_GRAY_12] = GRAY(12),
    [COLOR_WHITE_30_6] = WHITE(30.6f),
    [COLOR_BLACK_178_5] = BLACK(178.5f),
    [COLOR_BLACK_204] = BLACK(204),
    [COLOR_WHITE_23] = WHITE(23),
    [COLOR_GRAY_62] = GRAY(62),
    [COLOR_WHITE_56] = WHITE(56),
    [COLOR_GRAY_37] = GRAY(37),
    [COLOR_BLACK_230] = BLACK(230),
    [COLOR_GRAY_48] = GRAY(48),
    [COLOR_GRAY_44_44_46] = RGBA(44, 44, 46, 234.6f),
    [COLOR_BLACK_234_6] = BLACK(234.6f),
    [COLOR_ORANGE] = RGBA(255, 159, 10, 255),
};

enum material_gradient {
    GRADIENT_NONE,
    GRADIENT_COLUMN,
    GRADIENT_PANEL,
    GRADIENT_CHIP,
    GRADIENT_TRACK,
    GRADIENT_FOCUS,
    GRADIENT_CONFIRM,
    GRADIENT_TITLE,
    GRADIENT_TRAY,
    GRADIENT_KEY,
    GRADIENT_SPECIAL_KEY,
    GRADIENT_WELL,
};

#define SHADE(name, top, bottom) \
    static const struct Focal_LayerGradient name = {.from = top, .to = bottom}
SHADE(fujimod_column, GRAY(17), GRAY(7));
SHADE(fujimod_panel, GRAY(27), GRAY(14));
SHADE(fujimod_chip, GRAY(58), GRAY(38));
SHADE(fujimod_track, GRAY(38), GRAY(26));
SHADE(fujimod_focus, RGBA(92, 92, 94, 255), RGBA(61, 61, 63, 255));
SHADE(fujimod_confirm, RGBA(216, 58, 64, 255), RGBA(169, 29, 35, 255));
SHADE(fujimod_title, GRAY(38), GRAY(18));
SHADE(fujimod_tray, GRAY(20), GRAY(5));
SHADE(fujimod_key, GRAY(74), GRAY(51));
SHADE(fujimod_special_key, GRAY(44), GRAY(30));
SHADE(fujimod_well, GRAY(6), GRAY(18));
#undef SHADE

static const struct Focal_LayerGradient *const material_gradients[] = {
    [GRADIENT_NONE] = 0,
    [GRADIENT_COLUMN] = &fujimod_column,
    [GRADIENT_PANEL] = &fujimod_panel,
    [GRADIENT_CHIP] = &fujimod_chip,
    [GRADIENT_TRACK] = &fujimod_track,
    [GRADIENT_FOCUS] = &fujimod_focus,
    [GRADIENT_CONFIRM] = &fujimod_confirm,
    [GRADIENT_TITLE] = &fujimod_title,
    [GRADIENT_TRAY] = &fujimod_tray,
    [GRADIENT_KEY] = &fujimod_key,
    [GRADIENT_SPECIAL_KEY] = &fujimod_special_key,
    [GRADIENT_WELL] = &fujimod_well,
};

enum {
    MATERIAL_ROLE_COUNT = FOCAL_SURFACE_POPUP_CHECK + 1,
    FUJIMOD_ROLE_COUNT = FOCAL_SURFACE_POPUP,
};

struct material_record {
    uint8_t fill, edge, top_line, bottom_line, ink, gradient;
    uint8_t left, right, top, bottom;
};

#define MATERIAL(fill_, edge_, top_, bottom_, ink_, gradient_, left_, right_, top_width_, bottom_width_) \
    {fill_, edge_, top_, bottom_, ink_, gradient_, left_, right_, top_width_, bottom_width_}

static const struct material_record high_contrast[MATERIAL_ROLE_COUNT] = {
    [FOCAL_SURFACE_COLUMN] = MATERIAL(COLOR_BLACK_224_4, COLOR_WHITE, 0, 0, 0, GRADIENT_NONE, 0, 2, 0, 0),
    [FOCAL_SURFACE_PANEL] = MATERIAL(COLOR_BLACK, 0, 0, 0, 0, GRADIENT_NONE, 0, 0, 0, 0),
    [FOCAL_SURFACE_CHIP] = MATERIAL(COLOR_BLACK, COLOR_WHITE, 0, 0, 0, GRADIENT_NONE, 2, 2, 2, 2),
    [FOCAL_SURFACE_TRACK] = MATERIAL(COLOR_WHITE_25_5, COLOR_WHITE_114_75, 0, 0, 0, GRADIENT_NONE, 1, 1, 1, 1),
    [FOCAL_SURFACE_FOCUS] = MATERIAL(COLOR_WHITE_51, COLOR_YELLOW, 0, 0, 0, GRADIENT_NONE, 3, 3, 3, 3),
    [FOCAL_SURFACE_DIVIDER] = MATERIAL(COLOR_CLEAR, COLOR_WHITE_140_25, 0, 0, 0, GRADIENT_NONE, 0, 0, 2, 0),
    [FOCAL_SURFACE_ACCENT] = MATERIAL(COLOR_PURPLE, 0, 0, 0, 0, GRADIENT_NONE, 0, 0, 0, 0),
    [FOCAL_SURFACE_CONFIRM] = MATERIAL(COLOR_CONFIRM_BLUE, 0, 0, 0, 0, GRADIENT_NONE, 0, 0, 0, 0),
    [FOCAL_SURFACE_TITLE] = MATERIAL(COLOR_BLACK, 0, 0, 0, 0, GRADIENT_NONE, 0, 0, 0, 0),
    [FOCAL_SURFACE_TEXT_AREA] = MATERIAL(COLOR_BLACK, 0, 0, 0, 0, GRADIENT_NONE, 0, 0, 0, 0),
    [FOCAL_SURFACE_TRAY] = MATERIAL(COLOR_BLACK, 0, 0, 0, 0, GRADIENT_NONE, 0, 0, 0, 0),
    [FOCAL_SURFACE_KEY] = MATERIAL(COLOR_GRAY_58_58_60, COLOR_WHITE_127_5, 0, 0, 0, GRADIENT_NONE, 1, 1, 1, 1),
    [FOCAL_SURFACE_SPECIAL_KEY] = MATERIAL(COLOR_GRAY_28_28_30, COLOR_WHITE_127_5, 0, 0, 0, GRADIENT_NONE, 1, 1, 1, 1),
    [FOCAL_SURFACE_KEY_FOCUS] = MATERIAL(COLOR_CLEAR, COLOR_YELLOW, 0, 0, 0, GRADIENT_NONE, 4, 4, 4, 4),
    [FOCAL_SURFACE_WELL] = MATERIAL(COLOR_BLACK, COLOR_WHITE_102, 0, 0, 0, GRADIENT_NONE, 1, 1, 1, 1),
    [FOCAL_SURFACE_MARK] = MATERIAL(COLOR_YELLOW, 0, 0, 0, 0, GRADIENT_NONE, 0, 0, 0, 0),
    [FOCAL_SURFACE_CHOSEN] = MATERIAL(COLOR_WHITE_61_2, 0, 0, 0, 0, GRADIENT_NONE, 0, 0, 0, 0),
    [FOCAL_SURFACE_POPUP] = MATERIAL(COLOR_BLACK, COLOR_WHITE, 0, 0, 0, GRADIENT_NONE, 2, 2, 2, 2),
    [FOCAL_SURFACE_POPUP_CURSOR] = MATERIAL(COLOR_WHITE_51, COLOR_YELLOW, 0, 0, 0, GRADIENT_NONE, 3, 3, 3, 3),
    [FOCAL_SURFACE_POPUP_SEPARATOR] = MATERIAL(COLOR_WHITE_102, 0, 0, 0, 0, GRADIENT_NONE, 0, 0, 0, 0),
    [FOCAL_SURFACE_POPUP_CHECK] = MATERIAL(COLOR_WHITE, 0, 0, 0, 0, GRADIENT_NONE, 0, 0, 0, 0),
};

/* Fujimod shades its plates. Glass and Fujimod share the native popup panel. */
static const struct material_record fujimod[FUJIMOD_ROLE_COUNT] = {
    [FOCAL_SURFACE_COLUMN] = MATERIAL(COLOR_GRAY_12, COLOR_WHITE_25_5, 0, 0, 0, GRADIENT_COLUMN, 0, 1, 0, 0),
    [FOCAL_SURFACE_PANEL] = MATERIAL(COLOR_GRAY_20, 0, 0, 0, 0, GRADIENT_PANEL, 0, 0, 0, 0),
    [FOCAL_SURFACE_CHIP] = MATERIAL(COLOR_GRAY_48, 0, COLOR_WHITE_51, COLOR_BLACK_178_5, 0, GRADIENT_CHIP, 0, 0, 0, 0),
    [FOCAL_SURFACE_TRACK] = MATERIAL(COLOR_GRAY_32, 0, COLOR_WHITE_30_6, COLOR_BLACK_204, 0, GRADIENT_TRACK, 0, 0, 0, 0),
    [FOCAL_SURFACE_FOCUS] = MATERIAL(COLOR_GRAY_76_76_78, COLOR_WHITE, 0, 0, 0, GRADIENT_FOCUS, 2, 2, 2, 2),
    [FOCAL_SURFACE_DIVIDER] = MATERIAL(COLOR_CLEAR, COLOR_BLACK, COLOR_WHITE_23, 0, 0, GRADIENT_NONE, 0, 0, 1, 0),
    [FOCAL_SURFACE_ACCENT] = MATERIAL(COLOR_RED_212_40_47, 0, 0, 0, 0, GRADIENT_NONE, 0, 0, 0, 0),
    [FOCAL_SURFACE_CONFIRM] = MATERIAL(COLOR_RED_192_43_49, 0, 0, 0, 0, GRADIENT_CONFIRM, 0, 0, 0, 0),
    [FOCAL_SURFACE_TITLE] = MATERIAL(COLOR_GRAY_28, 0, 0, 0, 0, GRADIENT_TITLE, 0, 0, 0, 0),
    [FOCAL_SURFACE_TEXT_AREA] = MATERIAL(COLOR_BLACK_209, 0, 0, 0, 0, GRADIENT_NONE, 0, 0, 0, 0),
    [FOCAL_SURFACE_TRAY] = MATERIAL(COLOR_GRAY_12, 0, 0, 0, 0, GRADIENT_TRAY, 0, 0, 0, 0),
    [FOCAL_SURFACE_KEY] = MATERIAL(COLOR_GRAY_62, 0, COLOR_WHITE_56, COLOR_BLACK_178_5, 0, GRADIENT_KEY, 0, 0, 0, 0),
    [FOCAL_SURFACE_SPECIAL_KEY] = MATERIAL(COLOR_GRAY_37, 0, COLOR_WHITE_56, COLOR_BLACK_178_5, 0, GRADIENT_SPECIAL_KEY, 0, 0, 0, 0),
    [FOCAL_SURFACE_KEY_FOCUS] = MATERIAL(COLOR_CLEAR, COLOR_WHITE, 0, 0, 0, GRADIENT_NONE, 2, 2, 2, 2),
    [FOCAL_SURFACE_WELL] = MATERIAL(COLOR_GRAY_12, COLOR_BLACK_230, 0, COLOR_WHITE_25_5, 0, GRADIENT_WELL, 0, 0, 0, 1),
    [FOCAL_SURFACE_MARK] = MATERIAL(COLOR_RED_229_51_58, 0, 0, 0, 0, GRADIENT_NONE, 0, 0, 0, 0),
    [FOCAL_SURFACE_CHOSEN] = MATERIAL(COLOR_WHITE_61_2, 0, 0, 0, 0, GRADIENT_NONE, 0, 0, 0, 0),
};

/* Fujimod's recessed wells shade inside their top edge. */
static const struct {
    uint8_t color, height;
} fujimod_shades[FUJIMOD_ROLE_COUNT] = {
    [FOCAL_SURFACE_WELL] = {COLOR_BLACK_230, 4},
};

static const struct Focal_Material popup[] = {
    {RGBA(30, 30, 32, 255), {RGBA(62, 62, 66, 255), CLAY_BORDER_OUTSIDE(1)}},
    {RGBA(58, 58, 60, 255)},
    {RGBA(50, 50, 53, 255)},
    {RGBA(42, 127, 255, 255)},
};

static const struct Focal_Material mark_chosen[] = {
    [FOCAL_MATERIAL_GLASS] = {RGBA(44, 44, 46, 234.6f), .ink = RGBA(255, 159, 10, 255)},
    [FOCAL_MATERIAL_HIGH_CONTRAST] = {RGBA(255, 214, 10, 255), .ink = BLACK(255)},
    [FOCAL_MATERIAL_FUJIMOD] = {RGBA(229, 51, 58, 255), .ink = WHITE(255)},
};

static struct Focal_Material material_from_record(const struct material_record *record)
{
    struct Focal_Material result = {0};
    result.fill = material_colors[record->fill];
    result.edge.color = material_colors[record->edge];
    result.edge.width.left = record->left;
    result.edge.width.right = record->right;
    result.edge.width.top = record->top;
    result.edge.width.bottom = record->bottom;
    result.top_line = material_colors[record->top_line];
    result.bottom_line = material_colors[record->bottom_line];
    result.ink = material_colors[record->ink];
    result.gradient = material_gradients[record->gradient];
    return result;
}

#undef MATERIAL
#undef GRAY


static float glass_tint(float channel, float lightness)
{
    return channel + (lightness < 50.0f
        ? -channel * (50.0f - lightness) / 50.0f
        : (200.0f - channel) * (lightness - 50.0f) / 50.0f);
}

static float glass_alpha(float alpha)
{
    return alpha < 0.0f ? 0.0f : alpha > 255.0f ? 255.0f : alpha;
}

static float glass_fill(float base, float opacity)
{
    const float ceiling = base + 0.3f < 0.97f ? base + 0.3f : 0.97f;
    return (base + (ceiling - base) * opacity) * 255.0f;
}

static float glass_edge(float base, float contrast)
{
    const float ceiling = base * 2.2f < 1.0f ? base * 2.2f : 1.0f;
    const float value = contrast <= 1.0f ? base + (ceiling - base) * contrast :
        ceiling + (1.0f - ceiling) * (contrast - 1.0f) * 1.5f;
    return glass_alpha(value * 255.0f);
}

static struct Focal_Material glass(enum Focal_MaterialRole role, float opacity, float contrast, float lightness)
{
    switch (role) {
    case FOCAL_SURFACE_COLUMN: {
        const float gray = glass_tint(22.0f - opacity * 10.0f, lightness);
        return (struct Focal_Material){RGBA(gray, gray, glass_tint(24.0f - opacity * 10.0f, lightness), glass_fill(0.50f, opacity)),
            {WHITE(glass_edge(0.20f, contrast)), {.right = 1}}};
    }
    case FOCAL_SURFACE_PANEL:
        return (struct Focal_Material){RGBA(glass_tint(26, lightness), glass_tint(26, lightness), glass_tint(28, lightness), glass_fill(0.84f, opacity))};
    case FOCAL_SURFACE_CHIP:
        return (struct Focal_Material){RGBA(glass_tint(20, lightness), glass_tint(20, lightness), glass_tint(22, lightness), glass_fill(0.52f, opacity)),
            {WHITE(glass_edge(0.09f, contrast)), CLAY_BORDER_OUTSIDE(1)},
            .top_line = WHITE(glass_edge(0.25f, contrast))};
    case FOCAL_SURFACE_TRACK:
        return (struct Focal_Material){WHITE(glass_alpha((0.05f + 0.05f * contrast) * 255.0f)),
            {WHITE(30.6f * contrast), CLAY_BORDER_OUTSIDE(1)}};
    case FOCAL_SURFACE_FOCUS:
        return (struct Focal_Material){WHITE(glass_alpha((0.15f + 0.11f * contrast) * 255.0f)),
            {WHITE(242.25f), CLAY_BORDER_OUTSIDE(2)},
            .top_line = WHITE(glass_edge(0.30f, contrast))};
    case FOCAL_SURFACE_DIVIDER:
        return (struct Focal_Material){BLACK(0), {WHITE(glass_edge(0.14f, contrast)), {.top = 1}}};
    case FOCAL_SURFACE_ACCENT:
        return (struct Focal_Material){RGBA(contrast > 0.5f ? 143 : 125,
                                          contrast > 0.5f ? 79 : 63,
                                          contrast > 0.5f ? 224 : 194, 255)};
    case FOCAL_SURFACE_CONFIRM:
        return (struct Focal_Material){RGBA(10, 107, 220, 255)};
    case FOCAL_SURFACE_TITLE:
        return (struct Focal_Material){RGBA(glass_tint(0, lightness), glass_tint(0, lightness), glass_tint(0, lightness), glass_fill(0.55f, opacity))};
    case FOCAL_SURFACE_TEXT_AREA:
        return (struct Focal_Material){RGBA(glass_tint(20, lightness), glass_tint(20, lightness), glass_tint(22, lightness), glass_fill(0.42f, opacity))};
    case FOCAL_SURFACE_TRAY:
        return (struct Focal_Material){RGBA(glass_tint(26, lightness), glass_tint(26, lightness), glass_tint(28, lightness), glass_fill(0.76f, opacity))};
    case FOCAL_SURFACE_KEY:
        return (struct Focal_Material){WHITE(glass_alpha((0.28f + 0.08f * contrast) * 255.0f)),
            {WHITE(glass_alpha(63.75f * contrast)), {.top = 1}}};
    case FOCAL_SURFACE_SPECIAL_KEY:
        return (struct Focal_Material){WHITE(glass_alpha((0.10f + 0.07f * contrast) * 255.0f)),
            {WHITE(glass_alpha(63.75f * contrast)), {.top = 1}}};
    case FOCAL_SURFACE_KEY_FOCUS:
        return (struct Focal_Material){BLACK(0), {WHITE(255), CLAY_BORDER_OUTSIDE(3)}};
    case FOCAL_SURFACE_WELL:
        return (struct Focal_Material){BLACK(glass_alpha((0.18f + 0.16f * opacity) * 255.0f))};
    case FOCAL_SURFACE_MARK:
        return (struct Focal_Material){RGBA(255, 159, 10, 255)};
    case FOCAL_SURFACE_CHOSEN:
        return (struct Focal_Material){WHITE(61.2f)};
    case FOCAL_SURFACE_POPUP:
    case FOCAL_SURFACE_POPUP_CURSOR:
    case FOCAL_SURFACE_POPUP_SEPARATOR:
    case FOCAL_SURFACE_POPUP_CHECK:
        return popup[role - FOCAL_SURFACE_POPUP];
    }
    return (struct Focal_Material){{0}};
}

/* These surfaces cover the backdrop. Track, focus and key inks are overlays
 * on those surfaces, so keep their own transparency for contrast. */
static int glass_backdrop_surface(enum Focal_MaterialRole role)
{
    switch (role) {
    case FOCAL_SURFACE_COLUMN:
    case FOCAL_SURFACE_PANEL:
    case FOCAL_SURFACE_CHIP:
    case FOCAL_SURFACE_TITLE:
    case FOCAL_SURFACE_TEXT_AREA:
    case FOCAL_SURFACE_TRAY:
        return 1;
    default:
        return 0;
    }
}

struct Focal_Material Focal_Material_surface(struct Focal_MaterialOptions options,
                                            enum Focal_MaterialRole role)
{
    if ((unsigned int)role >= MATERIAL_ROLE_COUNT) return (struct Focal_Material){{0}};
    if (role == FOCAL_SURFACE_CHOSEN && options.mark_chosen &&
        options.look < sizeof mark_chosen / sizeof *mark_chosen) return mark_chosen[options.look];
    if (options.look == FOCAL_MATERIAL_FUJIMOD) {
        if ((unsigned int)role >= FUJIMOD_ROLE_COUNT) return popup[role - FOCAL_SURFACE_POPUP];
        struct Focal_Material surface = material_from_record(&fujimod[role]);
        surface.top_shade = material_colors[fujimod_shades[role].color];
        surface.top_shade_height = fujimod_shades[role].height;
        return surface;
    }
    if (options.look == FOCAL_MATERIAL_HIGH_CONTRAST)
        return material_from_record(&high_contrast[role]);
    const float opacity = options.glass_opacity > 100 ? 1.0f : options.glass_opacity / 100.0f;
    const float contrast = options.glass_contrast > 150 ? 1.5f : options.glass_contrast / 100.0f;
    const float lightness = options.glass_lightness > 100 ? 100.0f : options.glass_lightness;
    struct Focal_Material surface = glass(role, opacity, contrast, lightness);
    if ((options.disabled_glass_effects & FOCAL_GLASS_TRANSLUCENCY) &&
        glass_backdrop_surface(role))
        surface.fill.a = 255.0f;
    if (options.disabled_glass_effects & FOCAL_GLASS_GLINT)
        surface.top_line.a = surface.bottom_line.a = 0.0f;
    return surface;
}

Clay_CornerRadius Focal_Material_corners(struct Focal_MaterialOptions options, float radius)
{
    return CLAY_CORNER_RADIUS(options.rounded && options.look != FOCAL_MATERIAL_FUJIMOD ? radius : 0);
}

void Focal_Material_lines(struct Focal_Material surface, float inset)
{
    /* Each line spans the element, less `inset` at each end. Their ids
     * derive from the element's, which may hold several surfaces' lines in
     * one component. */
    const uint32_t element = Clay_GetOpenElementId();
    if (surface.top_shade.a > 0 && surface.top_shade_height) {
        const struct Focal_LayerGradient shade = {
            .from = surface.top_shade,
            .to = {surface.top_shade.r, surface.top_shade.g, surface.top_shade.b, 0},
        };
        CLAY(((Clay_ElementId){.id = Focal_childID(element, 0x7fff0003u)}), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(surface.top_shade_height)}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .expand = {.width = -inset},
                         .offset = {.y = surface.edge.width.top}},
            .custom = {.customData = Focal_LayerLayout_gradientCopy(&shade)},
        }) {}
    }
    if (surface.top_line.a > 0) CLAY(((Clay_ElementId){.id = Focal_childID(element, 0x7fff0001u)}), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(1)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .expand = {.width = -inset},
                     .offset = {.y = surface.edge.width.top}},
        .backgroundColor = surface.top_line,
    }) {}
    if (surface.bottom_line.a > 0) CLAY(((Clay_ElementId){.id = Focal_childID(element, 0x7fff0002u)}), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(1)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .expand = {.width = -inset},
                     .attachPoints = {.element = CLAY_ATTACH_POINT_LEFT_BOTTOM,
                                      .parent = CLAY_ATTACH_POINT_LEFT_BOTTOM},
                     .offset = {.y = -(float)surface.edge.width.bottom}},
        .backgroundColor = surface.bottom_line,
    }) {}
}

void Focal_Material_textCase(struct Focal_MaterialOptions options, char *text)
{
    if (!options.uppercase && options.look != FOCAL_MATERIAL_FUJIMOD) return;
    for (; *text; ++text)
        if (*text >= 'a' && *text <= 'z') *text = (char)(*text - 'a' + 'A');
}

#undef BLACK
#undef WHITE
#undef RGBA

#define FOCAL_X100VI_MATERIAL_LOOK FOCAL_MATERIAL_GLASS
#define FOCAL_X100VI_ASSETS 0
#define FOCAL_X100VI_TITLE_TRACKING 3
#define FOCAL_X100VI_CONFIRMATION_TITLE_TRACKING -2
const struct Focal_Theme Focal_Theme_x100vi =
#include "focal_theme_x100vi.inc"
;
#undef FOCAL_X100VI_CONFIRMATION_TITLE_TRACKING
#undef FOCAL_X100VI_TITLE_TRACKING
#undef FOCAL_X100VI_ASSETS
#undef FOCAL_X100VI_MATERIAL_LOOK

/* Rows are whole pixels: a fractional pitch would round row edges unevenly
 * (alternating 57 and 58 px rows). The remainder stays below the last row. */
float Focal_Row_height(const struct Focal_Theme *theme, float screen_height)
{
    /* The design height keeps every row at its designed pitch on a taller
     * panel; a shorter one still shrinks the rows. */
    float height = theme->design_height ? (float)theme->design_height : screen_height;
    if (height > screen_height) height = screen_height;
    return theme->rows_per_page > 0.0f && height > theme->title_height ?
        (float)(unsigned int)((height - theme->title_height) / theme->rows_per_page) : 0.0f;
}

static unsigned short scale_unsigned(unsigned short value, unsigned int percent)
{
    return (unsigned short)(((unsigned int)value * percent + 50u) / 100u);
}

static short scale_signed(short value, unsigned int percent)
{
    int scaled = (int)value * (int)percent;
    return (short)(scaled < 0 ? -((-scaled + 50) / 100) : (scaled + 50) / 100);
}

int Focal_Theme_scale(const struct Focal_Theme *source, unsigned int percent,
                      struct Focal_Theme *scaled)
{
    if (!source || !scaled || !percent || percent > 200u) return -1;
    *scaled = *source;
#define SCALE(field) scaled->field = scale_unsigned(source->field, percent)
    SCALE(rail_width); SCALE(list_left); SCALE(tab_box_width); SCALE(tab_box_overhang);
    SCALE(tab_digit_size); SCALE(tab_camera_size); SCALE(tab_setup_size); SCALE(tab_playback_size);
    SCALE(key_action.left); SCALE(key_action.picker_left); SCALE(key_action.bottom);
    SCALE(key_action.height); SCALE(key_action.key_size);
    SCALE(key_action.gap); SCALE(key_action.padding_left);
    SCALE(key_action.padding_right); SCALE(key_action.glyph_gap);
    SCALE(key_action.text_size); SCALE(key_action.label_size);
    SCALE(key_action.cap_height); SCALE(key_action.cap_size); SCALE(key_action.cap_padding);
    SCALE(key_action.caption_size); SCALE(key_action.caption_tracking);
    SCALE(shift_grid.inset_right); SCALE(shift_grid.inset_top);
    SCALE(shift_grid.width); SCALE(shift_grid.height);
    SCALE(shift_grid.caption_height); SCALE(shift_grid.cursor_size); SCALE(shift_grid.cursor_border);
    SCALE(shift_grid.text_size); SCALE(shift_grid.tracking);
    SCALE(value_editor.heading_top); SCALE(value_editor.heading_height);
    SCALE(value_editor.heading_gap); SCALE(value_editor.heading_artwork_width);
    SCALE(value_editor.heading_artwork_text_size); SCALE(value_editor.section_left);
    SCALE(value_editor.section_right); SCALE(value_editor.section_gap);
    SCALE(value_editor.divider_width); SCALE(value_editor.divider_top);
    SCALE(value_editor.divider_height); SCALE(value_editor.field_top);
    SCALE(value_editor.field_inset); SCALE(value_editor.unit_gap);
    SCALE(value_editor.line_left); SCALE(value_editor.line_top);
    SCALE(value_editor.detail_top); SCALE(value_editor.detail_gap);
    SCALE(value_editor.wheel_near); SCALE(value_editor.wheel_far);
    SCALE(value_editor.list_pitch); SCALE(value_editor.list_side); SCALE(value_editor.list_padding);
    SCALE(value_editor.list_arrow); SCALE(value_editor.head_height); SCALE(value_editor.band_height);
    SCALE(value_editor.band_padding); SCALE(value_editor.notice_height); SCALE(value_editor.notice_size);
    SCALE(adjustment.width); SCALE(adjustment.icon_column); SCALE(adjustment.icon_height); SCALE(adjustment.line_top);
    SCALE(adjustment.line_bottom); SCALE(adjustment.line_right);
    SCALE(dial.edge_fade); SCALE(dial.value_size); SCALE(dial.unnamed_spacing);
    SCALE(dial.named_spacing_wide); SCALE(dial.named_spacing_medium);
    SCALE(dial.named_spacing_dense); SCALE(dial.tick_width);
    SCALE(dial.major_tick_height); SCALE(dial.minor_tick_height);
    SCALE(dial.sub_tick_width); SCALE(dial.sub_tick_height); SCALE(dial.tick_bottom);
    SCALE(dial.label_top); SCALE(dial.label_width);
    SCALE(dial.label_size); SCALE(dial.mark_width); SCALE(dial.mark_height);
    SCALE(dial.active_mark_height); SCALE(dial.mark_bottom); SCALE(dial.track_height);
    SCALE(switch_control.height); SCALE(switch_control.inset); SCALE(switch_control.gap);
    SCALE(switch_control.option_height); SCALE(switch_control.track_radius);
    SCALE(switch_control.option_radius); SCALE(switch_control.text_size);
    SCALE(choice_strip.cell_gap); SCALE(choice_strip.word_padding);
    SCALE(choice_strip.artwork_padding); SCALE(choice_strip.artwork_width);
    SCALE(choice_strip.artwork_height);
    SCALE(choice_strip.plate_radius); SCALE(choice_strip.plate_inset);
    SCALE(choice_strip.edge_fade);
    SCALE(row_card.radius); SCALE(row_card.named_well_height);
    SCALE(row_card.named_header_height); SCALE(row_card.name_left);
    SCALE(row_card.name_top); SCALE(row_card.name_size); SCALE(row_card.name_gap);
    SCALE(row_card.trailing_right); SCALE(row_card.trailing_top);
    SCALE(row_card.chevron_size); SCALE(row_card.chevron_inset);
    SCALE(row_card.title_chevron_inset);
    SCALE(slider.track_top); SCALE(slider.track_width); SCALE(slider.track_length);
    SCALE(slider.rail_width); SCALE(slider.rail_inset); SCALE(slider.limit_gap);
    SCALE(slider.line_width); SCALE(slider.limit_length); SCALE(slider.limit_width);
    SCALE(slider.knob_height); SCALE(slider.value_gap); SCALE(slider.value_top);
    SCALE(slider.value_width); SCALE(slider.value_height); SCALE(slider.value_size);
    SCALE(slider.touch_width);
    SCALE(picker.pitch); SCALE(picker.icon_height);
    SCALE(picker.symbol_width); SCALE(picker.symbol_height);
    SCALE(picker.track_left); SCALE(picker.track_width); SCALE(picker.strip_width);
    SCALE(picker.tick_width); SCALE(picker.tick_height); SCALE(picker.tick_inset); SCALE(picker.mark_height);
    SCALE(picker.name_size); SCALE(picker.name_tracking); SCALE(picker.name_min_height);
    SCALE(picker.name_padding_x); SCALE(picker.name_padding_y);
    SCALE(picker.check_lane_width); SCALE(picker.card_max_width);
    SCALE(picker.description_size); SCALE(picker.description_line_height);
    SCALE(picker.description_tracking); SCALE(picker.description_padding_x);
    SCALE(picker.description_padding_y);
    SCALE(frames.mark_size); SCALE(frames.mark_ring_width); SCALE(frames.mark_inset_right);
    SCALE(frames.mark_top); SCALE(frames.check_text_size); SCALE(frames.badge_size);
    SCALE(frames.badge_radius); SCALE(frames.badge_left); SCALE(frames.badge_top);
    SCALE(frames.badge_icon_size);
    SCALE(icon_column_width);
    SCALE(row_padding_left); SCALE(page_row_padding_left);
    SCALE(content_padding_left);
    SCALE(content_padding_right);
    SCALE(value_width_limit);
    SCALE(value_column_left); SCALE(value_column_width); SCALE(label_value_clearance);
    scaled->row_letter_spacing = scale_signed(source->row_letter_spacing, percent);
    SCALE(title_height);
    SCALE(title_text_size);
    SCALE(title_page_size);
    SCALE(title_total_size);
    SCALE(title_padding_right);
    SCALE(title_counter_gap);
    SCALE(tab_height);
    SCALE(guide_height);
    SCALE(value_padding_right);
    SCALE(chevron_width);
    SCALE(chevron_height);
    SCALE(disclosure_size);
    SCALE(scroll_arrow_width);
    SCALE(scrollbar_width);
    SCALE(scrollbar_picked_width);
    SCALE(scrollbar_hit_width);
    SCALE(scrollbar_min_length);
    SCALE(scrollbar_inset);
    SCALE(value_gap);
    SCALE(value_editor_group_gap);
    SCALE(value_field_padding_horizontal);
    SCALE(value_field_height);
    SCALE(value_field_corner_radius);
    SCALE(list_edge_padding);
    SCALE(key_reveal_margin);
    SCALE(row_gap);
    SCALE(fn_setting_row_pitch);
    SCALE(accent_width);
    SCALE(tab_separator_width);
    SCALE(icon_size);
    SCALE(icon_vector_height);
    SCALE(icon_vector_left);
    SCALE(icon_vector_top);
    SCALE(text_size);
    SCALE(popup_border_width);
    SCALE(popup_min_width);
    SCALE(popup_check_left);
    SCALE(popup_label_left);
    SCALE(popup_label_right);
    SCALE(popup_icon_gap);
    SCALE(popup_pointer_size);
    SCALE(live_chevron_gap);
    SCALE(popup_pointer_gap);
    SCALE(title_back_size);
    SCALE(popup_window_left);
    SCALE(popup_checkbox_size);
    SCALE(popup_title_icon_gap);
    SCALE(popup_title_left);
    SCALE(popup_window_back_gap);
    SCALE(popup_guide_bottom);
    SCALE(popup_tag_size);
    SCALE(popup_tag_right);
    SCALE(grid_code_size); SCALE(grid_code_inset_x); SCALE(grid_code_inset_y);
    SCALE(badge_width);
    SCALE(badge_height);
    SCALE(badge_gap);
    SCALE(badge_corner_radius);
    SCALE(badge_glyph_size); SCALE(badge_playback_size);
    SCALE(tab_gap);
    SCALE(focus_stripe_width);
    SCALE(group.margin); SCALE(group.group_gap); SCALE(group.row_height);
    SCALE(group.padding_left); SCALE(group.padding_right);
    SCALE(group.disclosure_width); SCALE(group.disclosure_right); SCALE(group.line_gap);
    SCALE(group.label_size); SCALE(group.title_size); SCALE(group.detail_size);
    SCALE(group.detail_line_height); SCALE(group.detail_gap);
    SCALE(group.tall_padding_top); SCALE(group.tall_padding_bottom);
    SCALE(group.section_size); SCALE(group.section_padding_top);
    SCALE(group.section_padding_bottom); SCALE(group.section_padding_left);
    SCALE(group.swatch_width); SCALE(group.swatch_inset); SCALE(group.corner_radius);
    SCALE(dialog_button_spacing);
    SCALE(confirmation_preferred_width); SCALE(confirmation_margin_horizontal);
    SCALE(confirmation_title_height);
    SCALE(confirmation_title_left); SCALE(confirmation_title_icon_gap);
    SCALE(confirmation_line_height); SCALE(confirmation_message_icon_gap);
    SCALE(confirmation_message_padding_x); SCALE(confirmation_message_padding_top);
    SCALE(confirmation_message_padding_bottom); SCALE(confirmation_border_width);
#undef SCALE
    scaled->back_shadow.radius = source->back_shadow.radius * (float)percent / 100.0f;
    scaled->back_shadow.spread = source->back_shadow.spread * (float)percent / 100.0f;
    scaled->back_shadow.offset_y = (int)scale_signed((short)source->back_shadow.offset_y, percent);
    scaled->back_outline_width = source->back_outline_width * (float)percent / 100.0f;
    scaled->title_back_shadow.radius = source->title_back_shadow.radius * (float)percent / 100.0f;
    scaled->title_back_shadow.offset_y = (int)scale_signed((short)source->title_back_shadow.offset_y, percent);
    scaled->window_shadow.radius = (source->window_shadow.radius * percent + 50u) / 100u;
    scaled->window_shadow.spread = source->window_shadow.spread * (float)percent / 100.0f;
    scaled->window_shadow.offset_y = (int)scale_signed((short)source->window_shadow.offset_y, percent);
    scaled->dialog_shadow.radius = scale_unsigned(source->dialog_shadow.radius, percent);
    scaled->dialog_shadow.spread = source->dialog_shadow.spread * (float)percent / 100.0f;
    scaled->dialog_shadow.offset_y = scale_signed(source->dialog_shadow.offset_y, percent);
    scaled->push_sheet_peek = source->push_sheet_peek * (float)percent / 100.0f;
    scaled->title_tracking = scale_signed(source->title_tracking, percent);
    return 0;
}
