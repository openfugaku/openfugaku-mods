#include "TitleBar.h"
#include "components_internal.h"
#include "focal_layer_layout.h"
#include "x70_glyphs.h"

static void append_decimal(unsigned int value, char *out, unsigned int *length)
{
    char digits[10];
    unsigned int count = 0;
    do {
        digits[count++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value && count < sizeof digits);
    while (count) out[(*length)++] = digits[--count];
}

static Clay_String counter_part(unsigned int value, int total)
{
    unsigned int length = 0;
    char *text = Focal_layoutText(16);
    if (!text) return (Clay_String){0};
    if (total) text[length++] = '/';
    append_decimal(value, text, &length);
    text[length] = '\0';
    return (Clay_String){.length = (int32_t)length, .chars = text};
}

struct Focal_TitleStyle Focal__titleStyle(const struct Focal_Theme *theme,
                                          enum Focal_TitleAppearance appearance)
{
    struct Focal_TitleStyle style = {
        .background = theme->title_background,
        .text = theme->title_text,
        .height = theme->title_height,
        .text_size = theme->title_text_size,
        .left = theme->popup_title_left,
        .right = theme->popup_label_right,
        .icon_gap = theme->popup_title_icon_gap,
        .tracking = theme->title_tracking,
        .divider = theme->title_divider,
    };
    if (theme->menu_title && appearance != FOCAL_TITLE_APPEARANCE_CONFIRMATION) {
        style.background = theme->menu_title->background;
        style.divider = theme->menu_title->divider;
        style.shadow = &theme->menu_title->shadow;
    } else if (appearance == FOCAL_TITLE_APPEARANCE_GROUPED_MENU) {
        style.background = theme->grouped_menu.title.background;
        style.divider = theme->grouped_menu.title.divider;
    }
    if (appearance == FOCAL_TITLE_APPEARANCE_LIVE ||
        appearance == FOCAL_TITLE_APPEARANCE_LIVE_FULL_PAGE) {
        style.background = theme->live_title_background;
        /* An opaque surface hides its own shadow; a live title does not. */
        style.shadow = 0;
        if (!theme->menu_title) style.divider = (Clay_Color){0};
    }
    if (appearance == FOCAL_TITLE_APPEARANCE_LIVE_SLIDER) {
        style.background = (Clay_Color){0, 0, 0, 153};
        style.text = (Clay_Color){255, 255, 255, 255};
        style.divider = (Clay_Color){72, 72, 76, 255};
        style.shadow = 0;
    }
    if (appearance == FOCAL_TITLE_APPEARANCE_MATERIAL_FULL_PAGE)
        style.background = Focal_Material_surface(theme->material, FOCAL_SURFACE_TITLE).fill;
    if (appearance == FOCAL_TITLE_APPEARANCE_CONFIRMATION) {
        style.background = theme->danger;
        style.divider = (Clay_Color){0};
        style.text = theme->text;
        style.height = theme->confirmation_title_height;
        style.text_size = theme->text_size;
        style.left = theme->confirmation_title_left;
        style.icon_gap = theme->confirmation_title_icon_gap;
        style.tracking = theme->confirmation_title_tracking;
    }
    if (appearance == FOCAL_TITLE_APPEARANCE_FULL_PAGE ||
        appearance == FOCAL_TITLE_APPEARANCE_LIVE_FULL_PAGE ||
        appearance == FOCAL_TITLE_APPEARANCE_MATERIAL_FULL_PAGE ||
        appearance == FOCAL_TITLE_APPEARANCE_PAGE_BAND) {
        style.left = theme->title_back_size + 2u * theme->popup_window_back_gap;
        style.full_page = appearance != FOCAL_TITLE_APPEARANCE_PAGE_BAND;
    }
    return style;
}

void Focal__titleSurface_open(const struct Focal_TitleStyle *style)
{
    if (!style->shadow) return;
    const Clay_LayoutConfig layout = {
        .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(style->height)},
    };
    /* A full-page band reserves its height in the column and draws above
     * the scrolling content so its shadow reaches that content. */
    if (style->full_page) {
        Clay__OpenElementWithId(FOCAL_ID("title-space"));
        Clay__ConfigureOpenElement((Clay_ElementDeclaration){.layout = layout});
    }
    Clay__OpenElementWithId(FOCAL_ID("title-surface"));
    Clay__ConfigureOpenElement((Clay_ElementDeclaration){
        .layout = layout,
        .floating = {.attachTo = style->full_page ? CLAY_ATTACH_TO_PARENT : 0},
        .custom = {.customData = Focal_LayerLayout_shadow(style->shadow)},
    });
}

void Focal__titleSurface_close(const struct Focal_TitleStyle *style)
{
    if (!style->shadow) return;
    Clay__CloseElement();
    if (style->full_page) Clay__CloseElement();
}

Clay_TextElementConfig Focal__titleTextConfig(const struct Focal_Theme *theme,
                                              enum Focal_TitleAppearance appearance)
{
    const struct Focal_TitleStyle style = Focal__titleStyle(theme, appearance);
    return (Clay_TextElementConfig){.fontSize = style.text_size,
        .textColor = style.text,
        .letterSpacing = style.tracking,
        .wrapMode = CLAY_TEXT_WRAP_NONE};
}

static void root_counter_text(const struct Focal_TitleBarProps *props,
                              const struct Focal_Theme *theme, Clay_Color color)
{
    CLAY_TEXT(counter_part((unsigned int)props->page + 1u, 0), CLAY_TEXT_CONFIG({
        .fontSize = theme->title_page_size, .textColor = color,
        .wrapMode = CLAY_TEXT_WRAP_NONE}));
    CLAY_TEXT(counter_part(props->pages, 1), CLAY_TEXT_CONFIG({
        .fontSize = theme->title_total_size, .textColor = color,
        .wrapMode = CLAY_TEXT_WRAP_NONE}));
}

static void root_title_counter(const struct Focal_TitleBarProps *props,
                               const struct Focal_Theme *theme,
                               Clay_ElementId id, Clay_Color color)
{
    FOCAL_LAYER(id,
        .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)},
            .childGap = theme->title_counter_gap,
            .childAlignment = {.y = CLAY_ALIGN_Y_BOTTOM}},
    ) {
        root_counter_text(props, theme, color);
    }
}

/* The selected custom setting, as the X100VI's title bar names it: C1 to C7,
 * or the icon of a file in no slot. The icon is a plate glyph, so it is its
 * own badge. `shown` zero keeps the space without drawing, for the centered
 * title. */
static void custom_badge(const struct Focal_TitleBarProps *props,
                         const struct Focal_Theme *theme, Clay_ElementId id, int shown)
{
    const Clay_Color hidden = {0, 0, 0, 0};
    char *text = Focal_layoutText(5);
    int length = 2;
    const int slot = props->custom_slot >= 1u && props->custom_slot <= 7u;
    if ((!slot && !props->custom_glyph) || !text) return;
    if (slot) { text[0] = 'C'; text[1] = (char)('0' + props->custom_slot); text[2] = '\0'; }
    else length = (int)x70_utf8_encode(text, props->custom_glyph);
    CLAY(id, {
        .layout = {.sizing = {CLAY_SIZING_FIXED(theme->badge_width), CLAY_SIZING_FIXED(theme->badge_height)},
            .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
        .backgroundColor = shown ? theme->custom_setting : hidden,
        .cornerRadius = CLAY_CORNER_RADIUS(theme->badge_corner_radius),
    }) {
        CLAY_TEXT(((Clay_String){.length = length, .chars = text}), CLAY_TEXT_CONFIG({
            /* A row icon's plate is 30 px tall at the 36 px icon size: scale
             * it to the badge's height. */
            .fontId = slot ? 1u : 0u,
            .fontSize = slot ? (uint16_t)(theme->badge_height * 7u / 10u) : (uint16_t)(theme->badge_height * 9u / 10u),
            .textColor = shown ? theme->title_background : hidden,
            .wrapMode = CLAY_TEXT_WRAP_NONE}));
    }
    CLAY(FOCAL_IDI("custom-gap", shown), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(theme->title_padding_right / 2u), CLAY_SIZING_FIT(0)}},
    }) {}
}

/* Root mode token is part of the title group, so Clay aligns it with the label. */
static void root_title_label_paint(const struct Focal_TitleBarProps *props,
                                   const struct Focal_Theme *theme, Clay_String title,
                                   struct Focal_BadgeAsset badge)
{
    if (badge.vector || badge.label) {
        CLAY(FOCAL_ID("badge"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(theme->badge_width),
                                  CLAY_SIZING_FIXED(theme->badge_height)},
                .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
            .backgroundColor = Focal_Theme_accent(theme, props->accent),
            .cornerRadius = CLAY_CORNER_RADIUS(theme->badge_corner_radius),
        }) {
            if (badge.vector) {
                CLAY(FOCAL_ID("playback"), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(theme->badge_playback_size),
                                          CLAY_SIZING_FIXED(theme->badge_playback_size)}},
                    .backgroundColor = theme->badge_glyph,
                    .image = {.imageData = (void *)(uintptr_t)badge.vector},
                }) {}
            } else {
                CLAY_TEXT(((Clay_String){.length = 1, .chars = badge.label}), CLAY_TEXT_CONFIG({
                    .fontSize = theme->badge_glyph_size, .textColor = theme->badge_glyph,
                    .wrapMode = CLAY_TEXT_WRAP_NONE}));
            }
        }
    }
    if (props->fit_title) {
        /* The rest of the bar before the counter: the title condenses into
         * it, and is clipped there at its narrowest. */
        Clay_TextElementConfig fitted = Focal__titleTextConfig(theme, props->appearance);
        fitted.fontId = (uint16_t)(fitted.fontId | X70_FONT_FIT);
        CLAY(FOCAL_ID("text"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)}},
            .clip = {.horizontal = true},
        }) { CLAY_TEXT(title, CLAY_TEXT_CONFIG(fitted)); }
        return;
    }
    CLAY(FOCAL_ID("text"), {
        .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)}},
    }) { CLAY_TEXT(title, Focal__titleTextConfig(theme, props->appearance)); }
}

static void root_title_label(const struct Focal_TitleBarProps *props,
                             const struct Focal_Theme *theme, Clay_String title)
{
    const struct Focal_BadgeAsset badge = Focal__badgeAsset(theme, props->badge_glyph, props->accent);
    const Clay_ElementId id = FOCAL_ID("label-group");
    const Clay_LayoutConfig layout = {
        .sizing = {props->fit_title ? CLAY_SIZING_GROW(0) : CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)},
        /* A fitted title keeps half the bar's right padding from the counter. */
        .padding = {.right = props->fit_title ? (uint16_t)(theme->title_padding_right / 2u) : 0},
        .childGap = (badge.vector || badge.label) ? theme->badge_gap : 0,
        .childAlignment = {.y = CLAY_ALIGN_Y_CENTER},
    };
    if (props->separate_text_paint) {
        FOCAL_LAYER(id, .layout = layout) { root_title_label_paint(props, theme, title, badge); }
    } else {
        CLAY(id, {.layout = layout}) { root_title_label_paint(props, theme, title, badge); }
    }
}

void Focal_TitleBar(struct Focal_TitleBarProps props)
{
    FOCAL_COMPONENT(TitleBar) {
    const struct Focal_Theme *theme = Focal_theme();
    const struct Focal_TitleStyle style = Focal__titleStyle(theme, props.appearance);
    Clay_String title = Focal_modelString(&props.title);
    title = Focal_text(title.chars, (unsigned int)title.length);
    unsigned int centered_inset = theme->content_padding_left > theme->title_padding_right ?
        theme->content_padding_left : theme->title_padding_right;
    Focal__titleSurface_open(&style);
    CLAY(FOCAL_ID("title"), {
        .layout = {
            .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(style.height)},
            .layoutDirection = CLAY_LEFT_TO_RIGHT,
            .padding = {theme->title_alignment == FOCAL_TITLE_ALIGN_CENTER ? centered_inset :
                            theme->content_padding_left,
                        theme->title_alignment == FOCAL_TITLE_ALIGN_CENTER ? centered_inset :
                            theme->title_padding_right, 0, 0},
            .childAlignment = {.y = CLAY_ALIGN_Y_CENTER},
        },
        .backgroundColor = style.background,
        .border = {.color = style.divider, .width = {.bottom = style.divider.a != 0}},
    }) {
        if (theme->title_alignment == FOCAL_TITLE_ALIGN_CENTER) {
            if (props.pages > 1) {
                root_title_counter(&props, theme,
                    FOCAL_ID("counter-spacer"),
                    (Clay_Color){0, 0, 0, 0});
            }
            custom_badge(&props, theme, FOCAL_ID("custom-spacer"), 0);
            CLAY(FOCAL_ID("centered-area"), {
                .layout = {
                    .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                    .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                       .y = CLAY_ALIGN_Y_CENTER},
                },
                .clip = {.horizontal = true},
            }) {
                if (title.length) {
                    root_title_label(&props, theme, title);
                }
            }
            custom_badge(&props, theme, FOCAL_ID("custom"), 1);
            if (props.pages > 1) {
                root_title_counter(&props, theme,
                    FOCAL_ID("counter"), style.text);
            }
        } else {
            if (title.length) {
                root_title_label(&props, theme, title);
            }
            /* A fitted title takes the space itself. */
            if (!props.fit_title || !title.length) CLAY(FOCAL_ID("spacer"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)}},
            }) {}
            custom_badge(&props, theme, FOCAL_ID("custom"), 1);
            if (props.pages > 1) {
                root_title_counter(&props, theme, FOCAL_ID("counter"), style.text);
            }
        }
    }
    Focal__titleSurface_close(&style);
    }
}

#if FOCAL_PREVIEWS
#include "focal_preview.h"
#include "focal_theme_assets.h"

FOCAL_PREVIEW("Page title",
               .description = "A page title with its position in a set of pages.") {
    (void)props;
    const struct Focal_Theme *theme = &Focal_Theme_x100vi;
    FOCAL_THEME(theme) {
        CLAY(FOCAL_ID("page"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM},
            .backgroundColor = theme->background,
        }) {
            FOCAL_TITLE_BAR(.title = {.utf8 = "IMAGE QUALITY"}, .page = 2, .pages = 5,
                            .appearance = FOCAL_TITLE_APPEARANCE_DEFAULT);
        }
    }
}
#endif
