#ifndef FOCAL_COMPONENTS_INTERNAL_H
#define FOCAL_COMPONENTS_INTERNAL_H

/* What the components share inside lib/focal/components. */
#include "focal_components.h"
#include "focal_presentation.h"
#include "focal_theme_assets.h"
#include "focal_ui.h"
#include "focal_layout_text.h"
#include "TitleBar.h"
#include <stdint.h>

/* An anchored popup panel: its top edge follows the anchor, a panel with no
 * laid-out anchor opens at the screen margin, and the panel never leaves
 * the margin. The caller draws its own content inside the panel. */
struct Focal_PopupPanelRequest {
    const struct Focal_Theme *theme;
    uint32_t anchor;
    float left, width, height;
    uint8_t presented;
    uint32_t focus_id;
    void (*on_dismiss)(void *context);
    void (*on_dismissed)(void *context);
    void *context;
};

struct Focal_PopupPanel {
    struct Focal_PresentationStyle style;
    struct Focal_PresentationProps presentation;
    struct Focal_Material material;
    Clay_CornerRadius corners;
};

struct Focal_PopupPanel Focal__popupPanel(struct Focal_PopupPanelRequest request);

/* The theme's artwork (struct Focal_ThemeAssets), nothing without one. */
static inline const struct Focal_ThemeAssets *Focal__assets(const struct Focal_Theme *theme)
{
    return theme ? theme->assets : 0;
}
static inline int Focal__resolveAsset(const struct Focal_Theme *theme, enum Focal_AssetRole role,
                                      struct Focal_ResolvedAsset *out)
{
    const struct Focal_ThemeAssets *assets = Focal__assets(theme);
    return assets && assets->resolve ? assets->resolve(role, out) : 0;
}
static inline enum Focal_AssetRole Focal__leadingAsset(const struct Focal_Theme *theme,
    const char *text, unsigned int *bytes, unsigned int *glyph)
{
    const struct Focal_ThemeAssets *assets = Focal__assets(theme);
    *bytes = *glyph = 0;
    return assets && assets->leading ? assets->leading(text, bytes, glyph) : FOCAL_ASSET_NONE;
}
static inline int Focal__keyCaption(const struct Focal_Theme *theme,
    const struct Focal_FooterHint *hint, char *text, unsigned int capacity,
    struct Focal_KeyCaption *out)
{
    const struct Focal_ThemeAssets *assets = Focal__assets(theme);
    return assets && assets->key_caption ?
        assets->key_caption(hint, text, capacity, out) : -1;
}
static inline int Focal__footerHint(const struct Focal_Theme *theme,
    const struct Focal_FooterHint *hint, char *text, unsigned int capacity)
{
    const struct Focal_ThemeAssets *assets = Focal__assets(theme);
    if (capacity) text[0] = 0;
    return assets && assets->footer_hint ? assets->footer_hint(hint, text, capacity) : -1;
}
static inline struct Focal_BadgeAsset Focal__badgeAsset(const struct Focal_Theme *theme,
    unsigned int glyph, unsigned char accent)
{
    const struct Focal_ThemeAssets *assets = Focal__assets(theme);
    return assets && assets->badge ? assets->badge(glyph, accent) : (struct Focal_BadgeAsset){0};
}
static inline struct Focal_TitleIcon Focal__titleIcon(const struct Focal_Theme *theme,
    const struct Focal_Row *title)
{
    const struct Focal_ThemeAssets *assets = Focal__assets(theme);
    return assets && assets->title_icon ? assets->title_icon(title) : (struct Focal_TitleIcon){0};
}
static inline const char *Focal__caption(const struct Focal_Theme *theme, unsigned int resource)
{
    const struct Focal_ThemeAssets *assets = Focal__assets(theme);
    return assets && assets->caption ? assets->caption(resource) : 0;
}
static inline unsigned int Focal__glyphLast(const struct Focal_Theme *theme)
{
    const struct Focal_ThemeAssets *assets = Focal__assets(theme);
    return assets ? assets->glyph_last : 0;
}
/* Letter spacing is drawn on plain printable ASCII only: a run with an inline icon glyph
 * (private-use UTF-8) or control byte keeps the font's own advances. */
static inline int Focal__trackable(const char *text, int length)
{
    for (int i = 0; i < length; ++i)
        if ((unsigned char)text[i] < 0x20 || (unsigned char)text[i] > 0x7e) return 0;
    return 1;
}

struct Focal_TitleStyle {
    Clay_Color background, text, divider;
    const struct Focal_LayerShadow *shadow;
    unsigned short height, text_size, left, right, icon_gap;
    short tracking;
    unsigned char full_page;
};
struct Focal_TitleStyle Focal__titleStyle(const struct Focal_Theme *theme,
                                          enum Focal_TitleAppearance appearance);
void Focal__titleSurface_open(const struct Focal_TitleStyle *style);
void Focal__titleSurface_close(const struct Focal_TitleStyle *style);
Clay_TextElementConfig Focal__titleTextConfig(const struct Focal_Theme *theme,
                                              enum Focal_TitleAppearance appearance);
unsigned int Focal__titleIconWidth(const struct Focal_Row *title,
                                   const struct Focal_Theme *theme);
unsigned int Focal__titleIconHeight(const struct Focal_TitleIcon *asset,
                                    const struct Focal_Theme *theme);
void Focal__windowTitleBar(const struct Focal_Row *title,
                           enum Focal_TitleAppearance appearance, int z_index,
                           const struct Focal_TitleArtwork *artwork);
unsigned int Focal__floatingOutline(const struct Focal_Theme *theme, unsigned int icon,
                                    float pixels);
unsigned int Focal__floatingShadowSource(const struct Focal_Theme *theme, unsigned int icon);

void Focal__listIcon(const struct Focal_Row *row, unsigned int role, unsigned char accent);

/* List and scroll accessors shared by the components that host a lazy list
 * and a scroll view. */
uint32_t Focal__lazyFocused(uint32_t owner, unsigned int rows_part);
int Focal__lazyRows(uint32_t owner, unsigned int rows_part,
                    struct Focal_LazyRows *out);
void Focal__lazyScrollMetrics(uint32_t owner, unsigned int scroll_part,
                              struct Focal_ScrollMetrics *out);
int Focal__lazyScrollTo(uint32_t owner, unsigned int scroll_part, float offset,
                        int immediate, uint32_t now_ms);

#endif
