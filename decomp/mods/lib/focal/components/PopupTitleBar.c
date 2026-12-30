#include "PopupTitleBar.h"
#include "components_internal.h"
#include "fm_focal_host_renderer.h"
#include "focal_ui.h"
#include "x70_vectors.h"
#include <string.h>

unsigned int Focal__titleIconHeight(const struct Focal_TitleIcon *asset,
                                    const struct Focal_Theme *theme)
{
    if (asset->glyph) return theme->text_size;
    return asset->vector ? theme->icon_vector_height : theme->text_size;
}

/* Title and row alignment follows the stock icon's ink, without its bearings. */
unsigned int Focal__titleIconWidth(const struct Focal_Row *title,
                                   const struct Focal_Theme *theme)
{
    int left;
    unsigned int width;
    if (!(title->icon_role || title->icon_glyph || title->icon_vector)) return 0;
    const struct Focal_TitleIcon asset = Focal__titleIcon(theme, title);
    const unsigned int height = Focal__titleIconHeight(&asset, theme);
    if (asset.glyph && FM_FocalRenderer_glyphBounds(asset.glyph,
            theme->text_size, &left, &width)) return width;
    if (!asset.glyph && asset.vector) {
        return x70_vectors_measure(asset.vector, height, &width) ? height : width;
    }
    return theme->text_size;
}

void Focal_PopupTitleBar_prefetch(const struct Focal_Row *title,
                                  enum Focal_TitleAppearance appearance)
{
    const struct Focal_Theme *theme = Focal_theme();
    const Clay_TextElementConfig label = Focal__titleTextConfig(theme, appearance);
    Clay_String text = Focal_modelString(&title->label);
    if (title->icon_role || title->icon_glyph || title->icon_vector) {
        const struct Focal_TitleIcon asset = Focal__titleIcon(theme, title);
        if (asset.glyph) {
            const Clay_TextElementConfig icon = {.fontSize = theme->text_size};
            Focal_prefetchText((Clay_StringSlice){.chars = asset.text,
                .length = (int32_t)strlen(asset.text)}, &icon);
        } else if (asset.vector) {
            FM_FocalRenderer_planVector(asset.vector, Focal__titleIconHeight(&asset, theme));
        }
    }
    if (text.length > 0)
        Focal_prefetchText((Clay_StringSlice){.chars = text.chars, .length = text.length}, &label);
}

void Focal_PopupTitleBar(struct Focal_PopupTitleBarProps props)
{
    if (!props.title) return;
    FOCAL_COMPONENT(PopupTitleBar) {
        Focal__windowTitleBar(props.title, props.appearance,
                              FOCAL_POPUP_OPTIONS_Z, props.artwork);
    }
}

#if FOCAL_PREVIEWS
#include "preview/sdk_preview.h"

FOCAL_PREVIEW("Image size popup title",
              .description = "A popup title pairs the setting name with trailing artwork above the list of image sizes.", .height = 225) {
    (void)props;
    SDK_PREVIEW_PAGE(.childGap = 12) {
        static const struct Focal_Row title = {
            .label = {.utf8 = "IMAGE SIZE"},
        };
        static const struct Focal_TitleArtwork artwork = {.id = X70_ICON_CAMERA, .width = 24, .height = 24};
        FOCAL_POPUP_TITLE_BAR(.title = &title, .artwork = &artwork);
        FOCAL_GROUP("options") {
            FOCAL_GROUP_ROW("large", .label = "L 3:2", .checked = 1);
            FOCAL_GROUP_ROW("medium", .label = "M 3:2");
        }
    }
}
#endif
