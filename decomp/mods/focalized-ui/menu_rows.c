/* Menu rows prepared for drawing: a model item's label, leading icon and
 * value, read from stock's resources and the item's action. */
#include "menu_rows.h"
#include "assets.h"
#ifndef FOCALIZED_STOCK_FACTS_ABSENT
#include "resources.h"
#endif
#include "focal_editor.h"
#include "live_slider.h"
#include "x70_glyphs.h"
#include "fujimod_actions.h"
#include "x70_action_resources.h"
#include "Grid.h"
#include "fm_stock_check_box.h"
#include "focal_ui.h"
#include <string.h>

void Focalized_menuTextSet(struct Focal_Text *out, const char *text)
{
    Focal_textSet(out, text);
}

void Focalized_menuTextAppend(struct Focal_Text *out, const char *text)
{
    unsigned int used = 0;
    while (used + 1u < sizeof out->utf8 && out->utf8[used]) ++used;
    if (text) while (*text && used + 1u < sizeof out->utf8) out->utf8[used++] = *text++;
    out->utf8[used] = 0;
}

void Focalized_menuTextInteger(struct Focal_Text *out, int value)
{
    char reverse[10];
    unsigned int count = 0, used = 0;
    unsigned int magnitude = value < 0 ? 0u - (unsigned int)value : (unsigned int)value;
    do { reverse[count++] = (char)('0' + magnitude % 10u); magnitude /= 10u; }
    while (magnitude && count < sizeof reverse);
    if (value < 0) out->utf8[used++] = '-';
    while (count) out->utf8[used++] = reverse[--count];
    out->utf8[used] = 0;
}

/* Native font icons exclude the font's byte-encoded text characters. */
int Focalized_menuIconGlyph(unsigned int code)
{
#ifdef FOCALIZED_ENCODING_GLYPH_FIRST
    return code >= FOCALIZED_ENCODING_GLYPH_FIRST && code <= FOCALIZED_ENCODING_ICON_LAST && (code < FOCALIZED_ENCODING_BYTE_GLYPH_FIRST || code > FOCALIZED_ENCODING_BYTE_GLYPH_LAST);
#else
    /* A body with no located stock font (resources.h names no encoding)
     * has no stock icon glyph. */
    (void)code;
    return 0;
#endif
}

void Focalized_menuRowIcon(struct Focal_Row *row, unsigned int icon)
{
    unsigned int glyph = 0;
    row->icon_role = FOCAL_ASSET_NONE;
    row->icon_glyph = 0;
    row->icon_vector = 0;
    if (!icon) return;
    /* Stock's check box artwork, which DISP. CUSTOM SETTING's rows and a mod's
     * check box rows carry; 0 on a body whose artwork is not located. */
    if (icon == FM_STOCK_CHECK_BOX_ON || icon == FM_STOCK_CHECK_BOX_OFF) {
        /* The row's own box, drawn in the theme, not stock's bitmap of one. */
        row->kind = icon == FM_STOCK_CHECK_BOX_ON ? FOCAL_ROW_KIND_CHECKBOX_ON :
            FOCAL_ROW_KIND_CHECKBOX_OFF;
        return;
    }
#ifdef FOCALIZED_ENCODING_GLYPH_FIRST
    if (icon <= FOCALIZED_ENCODING_CAPTION_LAST) {
        row->icon_role = Focalized_x70LeadingAsset(
            x70_action_resource_caption(icon, 0), 0, &glyph);
        if (row->icon_role == FOCAL_ASSET_NONE) row->icon_glyph = glyph;
        return;
    }
    row->icon_role = Focalized_x70AssetRole(icon);
    if (row->icon_role != FOCAL_ASSET_NONE) return;
    if (Focalized_menuIconGlyph(icon)) row->icon_glyph = icon;
    else if (icon > FOCALIZED_ENCODING_GLYPH_LAST) row->icon_vector = icon;
#else
    /* No stock caption, glyph or vector code is located on this body: a
     * row's icon code names nothing that can be drawn, so the row has none. */
    (void)glyph;
#endif
}

void Focalized_menuRowLabel(struct Focal_Row *row, const struct Focalized_MenuItem *item)
{
    const char *label = item->label_text ? item->label_text :
        x70_action_resource_caption(item->label, 0);
    unsigned int prefix_bytes = 0, leading_glyph = 0;
    if (!label) label = "";
    Focalized_menuRowIcon(row, 0);
    /* A stock label begins with its icon glyph; a label without one may
     * still carry an icon, as a declared row's does. */
    if (!item->label_text) {
        row->icon_role = Focalized_x70LeadingAsset(label, &prefix_bytes, &leading_glyph);
        if (row->icon_role == FOCAL_ASSET_NONE) row->icon_glyph = leading_glyph;
    }
    if (row->icon_role == FOCAL_ASSET_NONE && !row->icon_glyph)
        Focalized_menuRowIcon(row, item->icon_resource);
    Focalized_menuTextSet(&row->label, label + prefix_bytes);
    row->label_width = item->label_width;
}

void Focalized_menuOptionLabel(struct Focal_Row *row, const char *caption,
                               unsigned int icon)
{
    unsigned int prefix = 0, glyph = 0;
    if (!row) return;
    Focal_textSet(&row->label, caption);
    if (icon) {
        /* Some providers keep the stock caption's leading icon although the
         * option names that same artwork: the icon column draws it. */
        (void)Focalized_x70LeadingAsset(row->label.utf8, &prefix, &glyph);
        if (prefix) {
            const size_t length = strlen(row->label.utf8 + prefix);
            memmove(row->label.utf8, row->label.utf8 + prefix, length + 1u);
        }
        Focalized_menuRowIcon(row, icon);
    }
}

void Focalized_menuOptionArtwork(struct Focal_Row *row, const struct fujimod_action *action,
                               unsigned int key)
{
    enum Focal_AssetRole role = Focalized_x70AssetRole(action_artwork(action, key));
    struct Focal_ResolvedAsset asset;
    if (!Focalized_x70AssetResolve(role, &asset)) return;
    if (asset.kind == FOCAL_ASSET_KIND_GLYPH) row->value_icon_role = role;
    else row->value_vector_role = role;
}

/* The first code point of UTF-8 `text`. */
static unsigned int first_code(const char *text)
{
    const unsigned char *s = (const unsigned char *)text;
    if (s[0] < 0x80u) return s[0];
    if ((s[0] & 0xe0u) == 0xc0u) return (s[0] & 0x1fu) << 6 | (s[1] & 0x3fu);
    if ((s[0] & 0xf0u) == 0xe0u)
        return (s[0] & 0x0fu) << 12 | (s[1] & 0x3fu) << 6 | (s[2] & 0x3fu);
    return 0;
}

void Focalized_menuOptionRow(struct Focal_Row *row, const struct Focalized_MenuItem *item,
                           unsigned int key, unsigned int icon)
{
    action_caption(item->choice, key, row->label.utf8, sizeof row->label.utf8);
    if (!row->label.utf8[0]) {
        Focalized_menuOptionArtwork(row, item->choice, key);
        if (row->value_icon_role || row->value_vector_role) return;
        if (!icon) icon = action_artwork(item->choice, key);
    }
    /* A stock caption that begins with its icon glyph already draws it. */
    if (icon && (!Focalized_menuIconGlyph(icon) || first_code(row->label.utf8) != icon))
        Focalized_menuRowIcon(row, icon);
}

void Focalized_MenuItem_copy(struct Focalized_MenuItem *out, const struct Focalized_MenuItem *item)
{
    if (out == item) return;
    memcpy(out, item, sizeof *out);
    /* A by-value props transfer copies the pointer bits as well as the
     * adapters. Their operation tables identify the adapters even after
     * the enclosing item has moved. */
    if (out->stock_action.ops) {
        out->choice = &out->stock_action;
        if (out->menu_action.ops) out->stock_choice = &out->menu_action;
    } else if (out->menu_action.ops) {
        out->choice = &out->menu_action;
    }
}

void Focalized_menuSliderContent(struct Focal_SliderContent *out,
                               const struct Focalized_LiveSlider *slider, int level)
{
    out->current = level;
    out->minimum = slider->minimum;
    out->maximum = slider->maximum;
    out->live_image = 1;
    struct Focalized_MenuItem title = {.label = slider->title_resource};
    struct Focal_Row row = {0};
    Focalized_menuRowLabel(&row, &title);
    out->title = row.label;
    struct Focal_ResolvedAsset asset = {0};
    unsigned int glyph = row.icon_glyph;
    out->title_artwork = row.icon_vector;
    if (Focalized_x70AssetResolve(row.icon_role, &asset)) {
        if (asset.kind == FOCAL_ASSET_KIND_GLYPH) glyph = asset.id;
        else out->title_artwork = asset.id;
    }
    out->title_icon.utf8[0] = 0;
    if (glyph) out->title_icon.utf8[x70_utf8_encode(out->title_icon.utf8, glyph)] = 0;
    out->hints[0] = (struct Focal_FooterHint){FOCAL_FOOTER_GLYPH_CONFIRM, slider->hints_resource};
    out->hints[1] = (struct Focal_FooterHint){FOCAL_FOOTER_GLYPH_CANCEL, slider->hints_resource};
    int value = out->current - slider->center;
    char *text = out->value.utf8;
    unsigned int used = 0;
    if (value < 0) { text[used++] = '-'; value = -value; }
    else if (value > 0) text[used++] = '+';
    char digits[12];
    unsigned int count = 0;
    do { digits[count++] = (char)('0' + value % 10); value /= 10; } while (value && count < sizeof digits);
    while (count) text[used++] = digits[--count];
    text[used] = 0;
}
