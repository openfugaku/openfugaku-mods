#ifndef FOCAL_SDK_PREVIEW_H
#define FOCAL_SDK_PREVIEW_H

#include "../components_internal.h"
#include "focal_preview.h"
#include "focal_layer_gl.h"
#include "Group.h"
#include "Grid.h"
#include "sdk_artwork.h"
#include "KeyActionRow.h"
#include <string.h>
#include "x70_glyphs.h"
#include "x70_icons.h"

static inline int sdk_preview_resolve(enum Focal_AssetRole role, struct Focal_ResolvedAsset *out)
{
    switch (role) {
    case FOCAL_ASSET_TAB_CAMERA_1:
        *out = (struct Focal_ResolvedAsset){X70_ICON_CAMERA, FOCAL_ASSET_KIND_TAB_ICON, 1};
        break;
    case FOCAL_ASSET_TAB_CAMERA_2:
        *out = (struct Focal_ResolvedAsset){X70_ICON_CAMERA, FOCAL_ASSET_KIND_TAB_ICON, 2};
        break;
    case FOCAL_ASSET_TAB_SETUP_1:
        *out = (struct Focal_ResolvedAsset){X70_ICON_WRENCH, FOCAL_ASSET_KIND_TAB_ICON, 1};
        break;
    case FOCAL_ASSET_TAB_PLAYBACK_1:
        *out = (struct Focal_ResolvedAsset){X70_ICON_PLAYBACK, FOCAL_ASSET_KIND_TAB_ICON, 1};
        break;
    case FOCAL_ASSET_CHEVRON:
        *out = (struct Focal_ResolvedAsset){X70_ICON_DISCLOSURE, FOCAL_ASSET_KIND_VECTOR, 0};
        break;
    case FOCAL_ASSET_SCROLL_UP:
    case FOCAL_ASSET_SCROLL_DOWN:
        *out = (struct Focal_ResolvedAsset){
            role == FOCAL_ASSET_SCROLL_UP ? SDK_PREVIEW_ARROW_UP : SDK_PREVIEW_ARROW_DOWN,
            FOCAL_ASSET_KIND_VECTOR, 0,
        };
        break;
    default:
        return 0;
    }
    return 1;
}

static inline int sdk_preview_key_caption(const struct Focal_FooterHint *hint, char *text,
                                          unsigned int capacity, struct Focal_KeyCaption *out)
{
    if (!hint->text || !capacity) return -1;
    unsigned int length = 0;
    while (length + 1 < capacity && hint->text[length]) {
        text[length] = hint->text[length];
        ++length;
    }
    text[length] = 0;
    *out = (struct Focal_KeyCaption){.caption = text};
    switch (hint->glyph_role) {
    case FOCAL_FOOTER_GLYPH_CONFIRM: memcpy(out->label, "OK", 3); break;
    case FOCAL_FOOTER_GLYPH_CANCEL: memcpy(out->label, "BACK", 5); break;
    case FOCAL_FOOTER_GLYPH_Q_LONG_PRESS: memcpy(out->label, "Q", 2); break;
    }
    return 0;
}

enum { SDK_PREVIEW_CLOCK_TITLE = 1 };

static inline const char *sdk_preview_caption(unsigned int resource)
{
    return resource == SDK_PREVIEW_CLOCK_TITLE ? "DATE/TIME" : 0;
}

static const struct Focal_ThemeAssets sdk_preview_assets = {
    .resolve = sdk_preview_resolve, .key_caption = sdk_preview_key_caption,
    .caption = sdk_preview_caption, .glyph_last = 0xffff,
};

#define FOCAL_X100VI_MATERIAL_LOOK FOCAL_MATERIAL_GLASS
#define FOCAL_X100VI_ASSETS &sdk_preview_assets
#define FOCAL_X100VI_TITLE_TRACKING 5
#define FOCAL_X100VI_CONFIRMATION_TITLE_TRACKING 0
static const struct Focal_Theme sdk_preview_theme =
#include "focal_theme_x100vi.inc"
;
#undef FOCAL_X100VI_CONFIRMATION_TITLE_TRACKING
#undef FOCAL_X100VI_TITLE_TRACKING
#undef FOCAL_X100VI_ASSETS
#undef FOCAL_X100VI_MATERIAL_LOOK

static inline void preview_icon_tile(void *context, unsigned int index, int focused)
{
    static const unsigned int icons[] = {
        X70_ICON_CAMERA, X70_ICON_WIFI, X70_ICON_LOCK, X70_ICON_WRENCH,
        X70_ICON_PLAYBACK, X70_ICON_SHIFT, X70_ICON_CHECK, X70_ICON_INFINITY,
    };
    FOCAL_GRID_TILE(.grid = context, .index = index, .focused = focused, .artwork = icons[index]);
}

#define SDK_PREVIEW_CONTAINER(direction, ...) \
    FOCAL_THEME(&sdk_preview_theme) \
        CLAY(FOCAL_ID("preview page"), { \
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}, \
                       .layoutDirection = direction, __VA_ARGS__}, \
            .backgroundColor = Focal_Theme_x100vi.background, \
        })

#define SDK_PREVIEW_PAGE(...) SDK_PREVIEW_CONTAINER(CLAY_TOP_TO_BOTTOM, __VA_ARGS__)

#define SDK_PREVIEW_ROW(name, height, ...) \
    FOCAL_KEYED(name) \
        CLAY(FOCAL_ID("preview row"), { \
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(height)}, \
                       .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}, __VA_ARGS__}, \
        })

#define SDK_PREVIEW_LABEL(label) \
    CLAY_TEXT(CLAY_STRING(label), CLAY_TEXT_CONFIG({ \
        .fontSize = 28, .textColor = Focal_theme()->text, \
    }))

#endif
