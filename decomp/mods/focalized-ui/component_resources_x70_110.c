/* Native help-caption parsing and asset references for the key action row. */
#include "assets.h"
#include "x70_glyphs.h"
#include "focal_components.h"
#include "x70mod.h"
#include "resources.h"
#include "x70_action_resources.h"
#include <string.h>

struct Focal_MaterialOptions;
extern struct Focal_MaterialOptions Focalized_recipeEditorMaterial(void) __attribute__((weak));

/* The help captions use the stock font's button glyphs. Consume their leading
 * E120 spacer too, and keep the last button before the action word. */
static unsigned int key_caption(char **caption)
{
    unsigned int bytes, glyph, key = 0;
    for (;;) {
        while (**caption == ' ') ++*caption;
        Focalized_x70LeadingAsset(*caption, &bytes, &glyph);
        if (!bytes) break;
        if (glyph != FOCALIZED_KEY_GLYPH_SPACER) key = glyph;
        *caption += bytes;
    }
    while (**caption == ' ') ++*caption;
    char *end = *caption + strlen(*caption);
    while (end > *caption && end[-1] == ' ') *--end = 0;
    return key;
}

/* The arrows: stock's square key artwork, as this body's font has no arrows of its own. */
static unsigned int square_key(unsigned int glyph)
{
    switch (glyph) {
    case FOCALIZED_KEY_GLYPH_DOWN: return FOCALIZED_KEY_VECTOR_DOWN; /* DOWN */
    case FOCALIZED_KEY_GLYPH_LEFT: return FOCALIZED_KEY_VECTOR_LEFT; /* LEFT */
    case FOCALIZED_KEY_GLYPH_RIGHT: return FOCALIZED_KEY_VECTOR_RIGHT; /* RIGHT */
    case FOCALIZED_KEY_GLYPH_UP: return FOCALIZED_KEY_VECTOR_UP; /* UP */
    default: return 0;
    }
}

/* What a key's cap says: its name, or a glyph of the stock font. */
static void key_label(unsigned int glyph, char *utf8)
{
    switch (glyph) {
    case 'Q': strcpy(utf8, FOCAL_KEY_Q); return;
    case FOCALIZED_KEY_GLYPH_CONFIRM: strcpy(utf8, FOCAL_KEY_OK); return;
    case FOCALIZED_KEY_GLYPH_CANCEL: strcpy(utf8, FOCAL_KEY_BACK); return;
    case FOCALIZED_KEY_GLYPH_DISPLAY: strcpy(utf8, "DISP"); return;
    default: break;
    }
    utf8[0] = 0xe0u | (glyph >> 12);
    utf8[1] = 0x80u | ((glyph >> 6) & 63u);
    utf8[2] = 0x80u | (glyph & 63u);
    utf8[3] = 0;
}


int Focalized_KeyCaption_resolve(const struct Focal_FooterHint *hint,
                              char *text, unsigned int capacity,
                              struct Focal_KeyCaption *out)
{
    *out = (struct Focal_KeyCaption){0};
    if (Focalized_FooterHint_resolve(hint, text, capacity)) return -1;
    unsigned int key = key_caption(&text);
    if (hint->glyph_role == FOCAL_FOOTER_GLYPH_CONFIRM) key = FOCALIZED_KEY_GLYPH_CONFIRM;
    else if (hint->glyph_role == FOCAL_FOOTER_GLYPH_CANCEL) key = FOCALIZED_KEY_GLYPH_CANCEL;
    else if (hint->glyph_role == FOCAL_FOOTER_GLYPH_Q_LONG_PRESS) key = 'Q';
    else if (hint->glyph_role == FOCAL_FOOTER_GLYPH_LEFT) key = FOCALIZED_KEY_GLYPH_LEFT;
    out->caption = text;
    out->vector = square_key(key);
    if (key && !out->vector) key_label(key, out->label);
    return 0;
}

struct Focal_TitleIcon Focalized_TitleIcon_resolve(const struct Focal_Row *title)
{
    struct Focal_ResolvedAsset asset = {0};
    (void)Focalized_x70AssetResolve(title->icon_role, &asset);
    struct Focal_TitleIcon icon = {
        .glyph = asset.kind == FOCAL_ASSET_KIND_GLYPH ? asset.id : title->icon_glyph,
        .vector = asset.id ? asset.id : title->icon_vector,
    };
    if (icon.glyph) x70_utf8_encode(icon.text, icon.glyph);
    return icon;
}

static const char *stock_caption(unsigned int resource)
{
    return x70_action_resource_caption(resource, 0);
}

const struct Focal_ThemeAssets Focalized_themeAssets = {
    .resolve = Focalized_x70AssetResolve,
    .leading = Focalized_x70LeadingAsset,
    .key_caption = Focalized_KeyCaption_resolve,
    .footer_hint = Focalized_FooterHint_resolve,
    .badge = Focalized_badgeAsset,
    .title_icon = Focalized_TitleIcon_resolve,
    .caption = stock_caption,
    .glyph_last = FOCALIZED_ENCODING_GLYPH_LAST,
};

void (*Focalized_themeAdjust)(struct Focal_Theme *theme, const struct Focal_Theme *base);

const struct Focal_Theme *Focalized_theme(void)
{
    static struct Focal_Theme theme;
    if (!theme.assets) {
        theme = Focal_Theme_x100vi;
        theme.assets = &Focalized_themeAssets;
        /* Stock's pictograms show 9/8 as wide on the LCD (lib/stock-resources/exr2/glyphs,
         * lib/vectors); stock starts row labels 51 pixels after the icon. */
        theme.icon_column_width = 52;
        theme.reserve_empty_row_icon = 1;
        theme.title_tracking = 5;
        theme.confirmation_title_tracking = 0;
    }
    if (Focalized_themeAdjust) Focalized_themeAdjust(&theme, &Focal_Theme_x100vi);
    if (Focalized_recipeEditorMaterial) theme.material = Focalized_recipeEditorMaterial();
    return &theme;
}
