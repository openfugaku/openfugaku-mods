#include "WindowTitleBar.h"
#include "components_internal.h"
#include "fm_focal_host_renderer.h"
#include "focal_ui.h"
#include <string.h>

static Clay_String title_string(const struct Focal_Text *text)
{
    Clay_String value = Focal_modelString(text);
    return Focal_text(value.chars, (unsigned int)value.length);
}

static void window_title_content(const struct Focal_Row *title,
                                 const struct Focal_Theme *theme,
                                 enum Focal_TitleAppearance appearance,
                                 const struct Focal_TitleStyle *style,
                                 int z_index, int centered,
                                 unsigned int icon_width,
                                 const struct Focal_TitleIcon *asset,
                                 Clay_ElementId icon)
{
    if (icon_width) {
        const unsigned int icon_height = Focal__titleIconHeight(asset, theme);
        CLAY(icon, {
            .layout = {.sizing = {CLAY_SIZING_FIXED(icon_width),
                                  CLAY_SIZING_FIXED(icon_height)}},
        }) {
            if (asset->glyph) {
                int left = 0;
                unsigned int width;
                char *glyph = Focal_layoutText(sizeof asset->text);
                if (glyph) memcpy(glyph, asset->text, sizeof asset->text);
                Clay_String text = {.chars = glyph,
                    .length = glyph ? (int32_t)strlen(glyph) : 0};
                (void)FM_FocalRenderer_glyphBounds(asset->glyph, theme->text_size,
                                                &left, &width);
                CLAY(FOCAL_ID("glyph"), {
                    .layout = {.sizing = {CLAY_SIZING_FIT(0),
                                          CLAY_SIZING_FIXED(theme->text_size)}},
                    .floating = {.parentId = icon.id,
                        .zIndex = z_index, .offset = {.x = -(float)left},
                        .attachPoints = {.element = CLAY_ATTACH_POINT_LEFT_TOP,
                                         .parent = CLAY_ATTACH_POINT_LEFT_TOP},
                        .attachTo = CLAY_ATTACH_TO_ELEMENT_WITH_ID},
                }) {
                    if (glyph) CLAY_TEXT(text, CLAY_TEXT_CONFIG({
                        .fontSize = theme->text_size, .textColor = style->text,
                        .wrapMode = CLAY_TEXT_WRAP_NONE}));
                }
            } else if (asset->vector) {
                CLAY(FOCAL_ID("vector"), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(icon_width),
                                          CLAY_SIZING_FIXED(icon_height)}},
                    .backgroundColor = style->text,
                    .image = {.imageData = (void *)(uintptr_t)asset->vector},
                }) {}
            }
        }
    }
    Clay_String label = title_string(&title->label);
    if (centered) {
        CLAY(FOCAL_ID("centered-text"), {
            .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)}},
        }) { CLAY_TEXT(label, Focal__titleTextConfig(theme, appearance)); }
    } else {
#ifdef XP4_TARGET
        /* A title wider than its bar condenses to fit (CONSTANT SPEED ZOOM/FOCUS (Fn) OPERATION). */
        Clay_TextElementConfig fitted = Focal__titleTextConfig(theme, appearance);
        fitted.fontId = (uint16_t)(fitted.fontId | X70_FONT_FIT);
        CLAY(FOCAL_ID("fitted-text"), {
            .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)}},
            .clip = {.horizontal = true},
        }) { CLAY_TEXT(label, CLAY_TEXT_CONFIG(fitted)); }
#else
        CLAY_TEXT(label, Focal__titleTextConfig(theme, appearance));
#endif
    }
}

void Focal__windowTitleBar(const struct Focal_Row *title,
                           enum Focal_TitleAppearance appearance, int z_index,
                           const struct Focal_TitleArtwork *artwork)
{
    const struct Focal_Theme *theme = Focal_theme();
    const struct Focal_TitleStyle style = Focal__titleStyle(theme, appearance);
    const unsigned int icon_width = Focal__titleIconWidth(title, theme);
    const struct Focal_TitleIcon asset = Focal__titleIcon(theme, title);
    const int centered = theme->title_alignment == FOCAL_TITLE_ALIGN_CENTER;
    const Clay_ElementId icon = FOCAL_ID("icon");
    Focal__titleSurface_open(&style);
    CLAY(FOCAL_ID("title"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0),
                              CLAY_SIZING_FIXED(style.height)},
                   .padding = {centered ? (style.left > style.right ? style.left : style.right) : style.left,
                               centered ? (style.left > style.right ? style.left : style.right) : style.right,
                               0, 0},
                   .childGap = centered ? 0 : (icon_width ? style.icon_gap : 0),
                   .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        .backgroundColor = style.background,
        .border = {.color = style.divider, .width = {.bottom = style.divider.a != 0}},
    }) {
        if (centered) {
            CLAY(FOCAL_ID("centered-group"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                           .layoutDirection = CLAY_LEFT_TO_RIGHT,
                           .childGap = icon_width ? style.icon_gap : 0,
                           .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                              .y = CLAY_ALIGN_Y_CENTER}},
                .clip = {.horizontal = true},
            }) {
                window_title_content(title, theme, appearance, &style, z_index,
                                     1, icon_width, &asset, icon);
            }
        } else {
            window_title_content(title, theme, appearance, &style, z_index,
                                 0, icon_width, &asset, icon);
        }
        if (artwork && artwork->id && artwork->width && artwork->height) {
            const unsigned int height = theme->text_size;
            const unsigned int width = (artwork->width * height + artwork->height / 2u) /
                artwork->height;
            CLAY(FOCAL_ID("value-artwork"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(width),
                                      CLAY_SIZING_FIXED(height)}},
                .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = z_index,
                    .attachPoints = {.element = CLAY_ATTACH_POINT_RIGHT_CENTER,
                                     .parent = CLAY_ATTACH_POINT_RIGHT_CENTER},
                    .offset = {.x = -(float)style.right}},
                .image = {.imageData = (void *)(uintptr_t)artwork->id},
                .backgroundColor = style.text,
            }) {}
        } else if (title->value.utf8[0]) {
            CLAY(FOCAL_ID("value"), {
                .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)}},
                .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = z_index,
                    .attachPoints = {.element = CLAY_ATTACH_POINT_RIGHT_CENTER,
                                     .parent = CLAY_ATTACH_POINT_RIGHT_CENTER},
                    .offset = {.x = -(float)style.right}},
            }) {
                CLAY_TEXT(title_string(&title->value),
                          Focal__titleTextConfig(theme, appearance));
            }
        }
    }
    Focal__titleSurface_close(&style);
}

void Focal_WindowTitleBar(struct Focal_WindowTitleBarProps props)
{
    if (!props.title) return;
    FOCAL_COMPONENT(WindowTitleBar) {
        Focal__windowTitleBar(props.title, props.appearance, props.z_index, 0);
    }
}

#if FOCAL_PREVIEWS
#include "preview/sdk_preview.h"

FOCAL_PREVIEW("Settings and warning titles",
              .description = "A floating window title shows the standard settings appearance and the confirmation appearance.", .height = 170) {
    (void)props;
    SDK_PREVIEW_PAGE(.childGap = 16) {
        static const struct Focal_Row settings = {.label = {.utf8 = "SOUND SET-UP"}};
        static const struct Focal_Row warning = {.label = {.utf8 = "FORMAT"}};
        FOCAL_KEYED("settings") FOCAL_WINDOW_TITLE_BAR(.title = &settings, .z_index = FOCAL_POPUP_OPTIONS_Z);
        FOCAL_KEYED("warning") FOCAL_WINDOW_TITLE_BAR(.title = &warning, .z_index = FOCAL_POPUP_OPTIONS_Z,
                                                     .appearance = FOCAL_TITLE_APPEARANCE_CONFIRMATION);
    }
}
#endif
