/* The Q (quick) menu of the X-Processor Pro bodies: its sixteen tiles, the
 * focused tile's title and values, and every value's artwork, read from
 * stock's own Q table (the target's XPP_FOCAL_Q_TABLE through
 * menu_table_by_key). The screen that draws it is shared
 * (focalized-ui/q_menu_view.c); the X70 reads the same contract from its own
 * menu tree (focalized-ui/q_menu_x70_110.c).
 *
 * Stock's Q table is a section (property XPP_FOCAL_Q_SECTION_PROPERTY) of
 * sixteen rows in reading order. Each row's child is the setting's value
 * table; the row resources' word XPP_FOCAL_Q_TITLE_WORD names the tile and the
 * value records' words XPP_FOCAL_Q_ART_WORD and the one after carry up to two
 * stock 0xff value artwork ids. Stock's row state bytes at
 * XPP_FOCAL_Q_STATE_OFFSET + tile mark tiles it dims.
 *
 * Read-only: every key and setting write stays stock's. Body numbers are
 * XPP_FOCAL_Q_* in the target header; the rules one body adds are the weak
 * hooks of xpp_focal_q.h, which that body's file defines. */
#include "focal_q_menu.h"
#include "focal_q_paints.h"
#include "q_artwork.h"
#include "xpp_focal_q.h"
#include "xpp_menu_cursor.h"
#include "xpp_focal_menu.h"
#include "xpp_menu_entries.h"
#include "xpp_menu_lists.h"
#include "focal_components.h"
#include "Grid.h"
#include "x70_icons.h"
#include <stddef.h>
#include <string.h>

extern __attribute__((long_call)) struct menu_table *menu_table_by_key(unsigned int key);
extern unsigned int menu_value_resource(unsigned int key, unsigned int property,
                                        unsigned int value, unsigned int field);
extern unsigned int menucom_request(unsigned int property, unsigned int value);
extern __attribute__((long_call)) unsigned long long setp_get_live64(unsigned int property);
extern int x70_vectors_measure(unsigned int id, unsigned int height, unsigned int *width);
/* The parse/raster predicate vector preparation itself runs (lib/vectors). */
extern int x70_vectors_ink_bounds(unsigned int id, unsigned int height,
                                  unsigned int canvas_width, unsigned int canvas_height,
                                  unsigned int *left, unsigned int *top,
                                  unsigned int *right, unsigned int *bottom);
/* Stock's resource record of an icon id, the GVFF artwork it points at. */
extern const void *icon_data(unsigned int id);

#define Q_TILES XPP_FOCAL_Q_TILES

static const struct Focal_Grid q_grid = {FOCAL_QUICK_MENU_GRID_LAYOUT};

extern volatile unsigned char custom_selected_slot;

static unsigned int q_value(unsigned int setting)
{
    if (XPP_FOCAL_Q_PROP_CUSTOM_SETTING && setting == XPP_FOCAL_Q_PROP_CUSTOM_SETTING)
        return custom_selected_slot;
    return FM_XppStock_settingKey(setting);
}

/* ---- Body hooks, defined weakly here ---------------------------------- */

__attribute__((weak)) int Focalized_qBodyOverride(unsigned int setting, unsigned int value,
                                                  struct Focalized_QArtwork out[2])
{
    (void)setting;
    (void)value;
    (void)out;
    return 0;
}

__attribute__((weak)) void Focalized_qBodyFocus(unsigned int tile)
{
    (void)tile;
}

__attribute__((weak)) int Focalized_qBodyAdjust(int direction)
{
    (void)direction;
    return 0;
}

__attribute__((weak)) int Focalized_qBodyValueWell(void)
{
    return 0;
}

__attribute__((weak)) int Focalized_qBodyLabelAbove(const struct Focalized_QArtwork *label,
                                                    const struct Focalized_QArtwork *number)
{
    (void)label;
    (void)number;
    return 0;
}

/* ---- The stock Q table ------------------------------------------------ */

static struct menu_table *q_table(void)
{
    struct menu_table *table = menu_table_by_key(XPP_FOCAL_Q_TABLE);
    if (!table || !table->rows || !table->resources ||
        table->property != XPP_FOCAL_Q_SECTION_PROPERTY)
        return 0;
    return table;
}

/* The value table of a tile's setting, or 0 for a row stock has no table for
 * (a mod-owned slot the menu engine has not refreshed). */
static const struct menu_table *tile_child(const struct menu_table *table, unsigned int tile)
{
    const struct menu_table *child;
    if (!table || tile >= Q_TILES) return 0;
    if ((unsigned int)table->rows[tile].key == XPP_MENU_ROW_END) return 0;
    child = (const struct menu_table *)table->rows[tile].child;
    if (!child || !child->property || !child->rows || !child->resources) return 0;
    return child;
}

#ifdef XPP_FOCAL_Q_SELECTABLE_TABLE
extern const struct menu_row quick_selectable_rows[];
#endif

static const struct menu_table *setting_child(unsigned int setting)
{
    struct menu_table *table = q_table();
    unsigned int tile;
    for (tile = 0; table && tile < Q_TILES; ++tile) {
        const struct menu_table *child = tile_child(table, tile);
        if (child && child->property == setting) return child;
    }
#ifdef XPP_FOCAL_Q_SELECTABLE_TABLE
    /* Fall back to stock's full Q-selectable table: before Q has opened in REC
     * the live Q table's children are unpopulated, and a tile may have been
     * removed or replaced by a mod. Check the live table first (mod entries),
     * then stock's ROM row list (keeps stock H/S badges when tone-curve
     * replaces those rows in Q). */
    table = menu_table_by_key(XPP_FOCAL_Q_SELECTABLE_TABLE);
    if (table && table->rows && table->property == XPP_FOCAL_Q_SECTION_PROPERTY) {
        for (tile = 0; tile < XPP_FOCAL_Q_MAX_VALUES; ++tile) {
            const struct menu_table *child;
            if ((unsigned int)table->rows[tile].key == XPP_MENU_ROW_END) break;
            child = (const struct menu_table *)table->rows[tile].child;
            if (child && child->property == setting && child->rows && child->resources)
                return child;
        }
    }
    for (tile = 0; tile < XPP_FOCAL_Q_MAX_VALUES; ++tile) {
        const struct menu_table *child;
        if ((unsigned int)quick_selectable_rows[tile].key == XPP_MENU_ROW_END) break;
        child = (const struct menu_table *)quick_selectable_rows[tile].child;
        if (child && child->property == setting && child->rows && child->resources)
            return child;
    }
#endif
    return 0;
}

/* The record of the value row holding `value` in a tile's value table. */
static const struct menu_resource *value_record(const struct menu_table *child,
                                                unsigned int value)
{
    unsigned int row;
    if (!child) return 0;
    for (row = 0; row < XPP_FOCAL_Q_MAX_VALUES; ++row) {
        unsigned int key = (unsigned int)child->rows[row].key;
        if (key == XPP_MENU_ROW_END) break;
        if (key == value) return &child->resources[row];
    }
    return 0;
}

_Static_assert(XPP_FOCAL_Q_STATE_OFFSET >= offsetof(struct FM_XppMenuCursor, trailing),
               "Q row state must follow the stock cursor prefix");

static unsigned int tile_state(unsigned int tile)
{
    const unsigned int prefix = offsetof(struct FM_XppMenuCursor, trailing);
    return tile < Q_TILES ? menu_node.trailing[XPP_FOCAL_Q_STATE_OFFSET - prefix + tile] : 0u;
}

/* ---- Artwork ---------------------------------------------------------- */

/* The painted columns of a stock Q artwork at `width` pixels: every path but
 * its bounds plate (the first path), with half of each outline's stroke and
 * one antialias pixel either side. 0 if unreadable. Stock's Q value canvases
 * are mostly empty plate, so a tile shows the ink alone. */
/* The painted columns of the paths that lie wholly at or right of canvas
 * column `from` (0: every path), at `width`; with `last_group`, of the
 * rightmost run of paths instead (ISO AUTO's box after its ISO letters). */
enum { Q_INK_GROUPS = 48 };
#define Q_INK_GROUP_GAP 2.0f
static int artwork_ink_from(unsigned int id, unsigned int width, unsigned int from,
                            int last_group, unsigned int *left, unsigned int *ink);

int FM_XppQ_artworkInk(unsigned int id, unsigned int width, unsigned int *left,
                   unsigned int *ink)
{
    return artwork_ink_from(id, width, 0, 0, left, ink);
}

int FM_XppQ_artworkInkOf(unsigned int id, unsigned int width, enum FM_XppQInk which,
                         unsigned int *left, unsigned int *ink)
{
    return artwork_ink_from(id, width, 0, which == FM_XPP_Q_INK_LAST_GROUP, left, ink);
}

static int artwork_ink_from(unsigned int id, unsigned int width, unsigned int from,
                            int last_group, unsigned int *left, unsigned int *ink)
{
    const unsigned int *header = icon_data(id);
    const unsigned char *cursor;
    float min_x, max_x, scale, ink_min = 0, ink_max = 0;
    float group_lo[Q_INK_GROUPS], group_hi[Q_INK_GROUPS];
    unsigned int path, painted = 0, groups = 0;
    if (!header || header[0] != XPP_FOCAL_Q_GVFF_MAGIC || header[7] || header[5] < 2) return 0;
    min_x = ((const float *)header)[10] < ((const float *)header)[12] ?
        ((const float *)header)[10] : ((const float *)header)[12];
    max_x = ((const float *)header)[10] > ((const float *)header)[12] ?
        ((const float *)header)[10] : ((const float *)header)[12];
    if (!(max_x > min_x)) return 0;
    scale = (float)width / (max_x - min_x);
    cursor = (const unsigned char *)header + 56u + header[6] * 36u;
    for (path = 0; path < header[5]; ++path) {
        const unsigned int *record = (const unsigned int *)cursor;
        const float *points = (const float *)(cursor + 52u + (record[11] & ~3u) + 4u);
        unsigned int pairs = record[12] / 8u, i;
        float extend = (record[0] & 1u) ? ((const float *)record)[9] * 0.5f : 0.0f;
        if (record[0] & ~3u || record[11] > 508u) return 0;
        if (path && (record[0] & 3u) && pairs) {
            float lo = points[0] - extend, hi = points[0] + extend;
            for (i = 1; i < pairs; ++i) {
                if (points[i * 2] - extend < lo) lo = points[i * 2] - extend;
                if (points[i * 2] + extend > hi) hi = points[i * 2] + extend;
            }
            if (last_group) {
                if (groups < Q_INK_GROUPS) {
                    group_lo[groups] = (lo - min_x) * scale;
                    group_hi[groups] = (hi - min_x) * scale;
                    ++groups;
                }
            } else if (!from || (lo - min_x) * scale >= (float)from) {
                if (!painted || lo < ink_min) ink_min = lo;
                if (!painted || hi > ink_max) ink_max = hi;
                painted = 1;
            }
        }
        cursor += 52u + (record[11] & ~3u) + 4u + record[12];
    }
    if (last_group && groups) {
        /* The rightmost run of paths no Q_INK_GROUP_GAP px apart. */
        float lo = group_lo[0], hi = group_hi[0];
        unsigned int k, grown = 1;
        for (k = 1; k < groups; ++k)
            if (group_hi[k] > hi) { lo = group_lo[k]; hi = group_hi[k]; }
        while (grown) {
            grown = 0;
            for (k = 0; k < groups; ++k)
                if (group_lo[k] < lo && group_hi[k] + Q_INK_GROUP_GAP >= lo) {
                    lo = group_lo[k];
                    grown = 1;
                }
        }
        ink_min = lo / scale + min_x;
        ink_max = hi / scale + min_x;
        painted = 1;
    }
    if (!painted) return 0;
    {
        int lo = (int)((ink_min - min_x) * scale) - 1;
        int hi = (int)((ink_max - min_x) * scale + 0.999f) + 1;
        if (lo < 0) lo = 0;
        if (hi > (int)width) hi = (int)width;
        if (hi <= lo) return 0;
        *left = (unsigned int)lo;
        *ink = (unsigned int)(hi - lo);
    }
    return 1;
}

/* The painted rows of a stock Q artwork at `height`, counted from the top as
 * the piece is drawn (the artwork's y axis points up), as FM_XppQ_artworkInk's
 * columns: every path but the bounds plate. */
int FM_XppQ_artworkRows(unsigned int id, unsigned int height, unsigned int *top,
                        unsigned int *bottom)
{
    const unsigned int *header = icon_data(id);
    const unsigned char *cursor;
    float min_y, max_y, scale, ink_min = 0, ink_max = 0;
    unsigned int path, painted = 0;
    if (!header || header[0] != XPP_FOCAL_Q_GVFF_MAGIC || header[7] || header[5] < 2) return 0;
    min_y = ((const float *)header)[11] < ((const float *)header)[13] ?
        ((const float *)header)[11] : ((const float *)header)[13];
    max_y = ((const float *)header)[11] > ((const float *)header)[13] ?
        ((const float *)header)[11] : ((const float *)header)[13];
    if (!(max_y > min_y)) return 0;
    scale = (float)height / (max_y - min_y);
    cursor = (const unsigned char *)header + 56u + header[6] * 36u;
    for (path = 0; path < header[5]; ++path) {
        const unsigned int *record = (const unsigned int *)cursor;
        const float *points = (const float *)(cursor + 52u + (record[11] & ~3u) + 4u);
        unsigned int pairs = record[12] / 8u, i;
        float extend = (record[0] & 1u) ? ((const float *)record)[9] * 0.5f : 0.0f;
        if (record[0] & ~3u || record[11] > 508u) return 0;
        if (path && (record[0] & 3u) && pairs) {
            for (i = 0; i < pairs; ++i) {
                const float lo = points[i * 2 + 1] - extend, hi = points[i * 2 + 1] + extend;
                if (!painted || lo < ink_min) ink_min = lo;
                if (!painted || hi > ink_max) ink_max = hi;
                painted = 1;
            }
        }
        cursor += 52u + (record[11] & ~3u) + 4u + record[12];
    }
    if (!painted) return 0;
    *top = (unsigned int)((max_y - ink_max) * scale);
    *bottom = (unsigned int)((max_y - ink_min) * scale + 0.999f);
    return 1;
}

/* Uses the same parse and ink probe as vector preparation. */
int FM_XppQ_drawableWidth(unsigned int id, unsigned int height, unsigned int *width)
{
    unsigned int left, top, right, bottom;
    return !x70_vectors_measure(id, height, width) && *width &&
        !x70_vectors_ink_bounds(id, height, *width, height,
                                &left, &top, &right, &bottom);
}

/* Stock artwork Focal can measure and read at the tile's icon size, and the
 * painted columns within its canvas (stock's canvases are mostly empty
 * plate). A mod may give a value artwork Focal's vector source cannot size or
 * parse; drawing it anyway failed the whole page's vector preparation. The
 * ink probe is the parse/ink step vector preparation runs before it
 * rasterizes. */
static void measure_art(struct Focalized_QArtwork *art)
{
    const struct FM_XppQArtwork *measured;
    if (!art->id || art->kind != FOCALIZED_Q_VALUE_VECTOR) return;
    measured = FM_XppQ_measure(art->id, q_grid.icon_size, FM_XPP_Q_INK_ALL);
    if (!measured->drawable) {
        memset(art, 0, sizeof *art);
        return;
    }
    art->width = measured->width;
    art->height = q_grid.icon_size;
    art->left = measured->left;
    art->ink = measured->ink;
    FM_XppQ_recordArtwork(art->id);
}

/* Copy short text stripped of any leading stock private-use glyph (U+F000..). */
void FM_XppQ_copyCaption(const char *source, char *out, unsigned int capacity)
{
    const unsigned char *bytes = (const unsigned char *)source;
    unsigned int length = 0;
    if (!out || !capacity) return;
    out[0] = 0;
    if (!source) return;
    if (bytes[0] == 0xefu && bytes[1] && bytes[2]) source += 3;
    while (*source == ' ') ++source;
    while (source[length] && length + 1u < capacity) ++length;
    while (length && ((unsigned char)source[length] & 0xc0u) == 0x80u) --length;
    if (length) memcpy(out, source, length);
    out[length] = 0;
}

/* The body's text for a resource word: a declared label, or stock's caption. */
static int resource_text(unsigned int word, char *out, unsigned int capacity)
{
    char buffer[FOCAL_TEXT_BYTES];
    const char *label = xpp_menu_word_text(word);
    if (label) {
        FM_XppQ_copyCaption(label, out, capacity);
        return out[0] != 0;
    }
    if (!word || !FM_XppStock_rowText(word, buffer)) return 0;
    FM_XppQ_copyCaption(buffer, out, capacity);
    return out[0] != 0;
}

/* The title keeps its leading stock pictogram: the title bar draws it. */
static int title_text(unsigned int word, struct Focal_Text *out)
{
    char buffer[FOCAL_TEXT_BYTES];
    const char *label = xpp_menu_word_text(word);
    if (label) {
        Focal_textSet(out, label);
        return out->utf8[0] != 0;
    }
    if (!word || !FM_XppStock_rowText(word, buffer)) return 0;
    Focal_textSet(out, buffer);
    return out->utf8[0] != 0;
}

/* One resource word as the tile draws it: a mod's declared label, stock
 * artwork, or stock text. */
/* Stock's NR, Color and Sharp values in their 47 px pieces (emulator
 * 2026-12-12): the badge plate 39 px of ink, rows 4..42; the digits 31 px,
 * rows 8..38. A mod's logo and value take the same places, the value
 * kept Q_TILE_MARGIN inside the tile. */
enum { Q_BADGE_HEIGHT = 39, Q_DIGIT_TOP = 8, Q_DIGIT_HEIGHT = 31, Q_TILE_MARGIN = 8 };

static void decode_word(unsigned int word, struct Focalized_QArtwork *art)
{
    if (!word) return;
    if ((word & XPP_FOCAL_Q_MOD_ICON_MASK) == XPP_FOCAL_Q_MOD_ICON_TAG) {
        const char *text = FM_XppMenu_quickText(word, &art->id);
        if (text) FM_XppQ_copyCaption(text, art->text.utf8, sizeof art->text.utf8);
        /* A value stands beside its setting's badge, as stock's Sharp -1
         * does: the mod's logo (Clarity's), measured as a stock piece. */
        if (art->text.utf8[0]) art->badge = FM_XppMenu_quickBadge(word);
        if (!art->text.utf8[0])
            (void)resource_text(XPP_TEXT_TAG | (word & 0xfffu), art->text.utf8,
                                sizeof art->text.utf8);
        if (art->text.utf8[0]) art->kind = FOCALIZED_Q_VALUE_TEXT;
        return;
    }
    if ((word >> 24) == 0xffu) {
        art->id = word;
        art->kind = FOCALIZED_Q_VALUE_VECTOR;
        measure_art(art);
        return;
    }
    if (!art->text.utf8[0]) (void)resource_text(word, art->text.utf8, sizeof art->text.utf8);
    if (art->text.utf8[0]) art->kind = FOCALIZED_Q_VALUE_TEXT;
}

/* Trimming a piece's canvas to its ink would close the gap stock leaves
 * between a value's icon and its number: a value of two pieces keeps that
 * spacing. */
static void space_pieces(struct Focalized_QArtwork out[2])
{
    if (out[0].kind == FOCALIZED_Q_VALUE_VECTOR && out[1].kind == FOCALIZED_Q_VALUE_VECTOR) {
        out[0].gap = XPP_FOCAL_Q_VALUE_GAP;
        out[1].gap = XPP_FOCAL_Q_VALUE_GAP;
    }
}

/* A tile's value artwork: the value's record words, or the caption when the
 * record carries no artwork; stock's lookup for a value the child table does
 * not hold. */
#if !defined(XPP_QUICK_VALUE_ICON_WORD0) && defined(XPP_SETP_AUTO3_MAX)
/* ISO AUTO<n> as stock's own Q screen composes it: the ISO label the numeric
 * values carry, the slot's maximum ISO in those values' digits, and above
 * the digits the slot's AUTO<n> box (its stock badge right of the label's
 * ISO letters). The digits stand and move as every numeric value does. */
/* A setting's conversion table: rows of four words, the stored code in
 * word 2 and the value it stands for in word 3 (ISO 3200 for the AUTO
 * maximum's code 4 and for ISO's key 0x17). */
extern const unsigned int *const setp_conv_tables[];
enum { CONV_ROWS_MAX = 48, CONV_END = 0xffffu };

static int conv_find(unsigned int setting, unsigned int column, unsigned int match,
                     unsigned int *found)
{
    const unsigned int *t = setp_conv_tables[setting];
    unsigned int i;
    for (i = 0; t && i < CONV_ROWS_MAX; ++i, t += 4) {
        if (t[0] == CONV_END && t[1] == CONV_END && t[2] == CONV_END && t[3] == CONV_END) break;
        if (t[column] == match) { *found = t[column ^ 1u]; return 1; }
    }
    return 0;
}

/* AUTO n shows the ISO it may rise to, in stock's own ISO picture, with the
 * AUTO box of the row's badge laid over the label part (the ISO letters). */
static int iso_auto_art(const struct menu_table *child, unsigned int value,
                        struct Focalized_QArtwork out[2])
{
    const unsigned int slot = XPP_SETP_AUTO3_MAX - (XPP_FOCAL_Q_ISO_AUTO_LAST - value);
    const struct menu_resource *own = value_record(child, value), *limit;
    struct Focalized_QArtwork box;
    const struct FM_XppQArtwork *box_group;
    unsigned int iso, key;
    if (!own || !conv_find(slot, 2, (unsigned int)setp_get_live64(slot), &iso) ||
        !conv_find(XPP_FOCAL_Q_PROP_ISO, 3, iso, &key) ||
        (key >= XPP_FOCAL_Q_ISO_AUTO_FIRST && key <= XPP_FOCAL_Q_ISO_AUTO_LAST))
        return 0;
    limit = value_record(child, key);
    if (!limit) return 0;
    memset(&box, 0, sizeof box);
    decode_word(limit->words[XPP_FOCAL_Q_ART_WORD], &out[0]);
    decode_word(limit->words[XPP_FOCAL_Q_ART_WORD + 1], &out[1]);
    decode_word(own->words[XPP_FOCAL_Q_ART_WORD], &box);
    if (out[0].kind != FOCALIZED_Q_VALUE_VECTOR || out[1].kind != FOCALIZED_Q_VALUE_VECTOR ||
        box.kind != FOCALIZED_Q_VALUE_VECTOR || !out[0].ink || box.height != out[1].height)
        return 0;
    box_group = FM_XppQ_measure(box.id, box.height, FM_XPP_Q_INK_LAST_GROUP);
    if (!box_group->ink) return 0;
    out[1].overlay = box.id;
    out[1].overlay_width = (unsigned short)box.width;
    out[1].overlay_left = box_group->left;
    out[1].overlay_ink = box_group->ink;
    return 1;
}
#endif

static void value_art_decode(const struct menu_table *child, unsigned int setting,
                             unsigned int value, struct Focalized_QArtwork out[2])
{
    const struct menu_resource *record;
    memset(out, 0, 2 * sizeof *out);
    /* ISO's automatic choices: their maximum ISO as the numeric values stand
     * (iso_auto_art), else stock's badge: the row's own, or composed. */
    if (setting == XPP_FOCAL_Q_PROP_ISO &&
        value >= XPP_FOCAL_Q_ISO_AUTO_FIRST && value <= XPP_FOCAL_Q_ISO_AUTO_LAST) {
#if !defined(XPP_QUICK_VALUE_ICON_WORD0) && defined(XPP_SETP_AUTO3_MAX)
        if (iso_auto_art(child, value, out)) return;
        memset(out, 0, 2 * sizeof *out);
#endif
        /* Otherwise stock's badge: the row's own, or composed. */
        if (!value_record(child, value)) {
            unsigned int automatic = (unsigned int)setp_get_live64(XPP_FOCAL_Q_PROP_ISO_AUTO);
            decode_word(menu_value_resource(XPP_FOCAL_Q_ISO_TABLE, XPP_FOCAL_Q_PROP_ISO_AUTO,
                                            automatic, XPP_FOCAL_Q_ISO_FIELD), &out[0]);
            return;
        }
    }
    record = value_record(child, value);
    if (record) {
#ifdef XPP_QUICK_VALUE_ICON_WORD0
        decode_word(record->words[0], &out[0]);
#else
        decode_word(record->words[XPP_FOCAL_Q_ART_WORD], &out[0]);
        decode_word(record->words[XPP_FOCAL_Q_ART_WORD + 1], &out[1]);
        if (!out[0].kind && !out[1].kind) {
            unsigned int caption = record->words[XPP_FOCAL_Q_CAPTION_WORD];
            decode_word(caption ? caption : record->words[1], &out[0]);
        }
#endif
        return;
    }
    if (!child || child->property == XPP_FOCAL_Q_PROP_NONE) return;
#ifdef XPP_QUICK_VALUE_ICON_WORD0
    decode_word(menu_value_resource(XPP_FOCAL_Q_TABLE, setting, value, 0), &out[0]);
#else
    decode_word(menu_value_resource(XPP_FOCAL_Q_TABLE, setting, value,
                                    XPP_FOCAL_Q_ART_WORD), &out[0]);
    decode_word(menu_value_resource(XPP_FOCAL_Q_TABLE, setting, value,
                                    XPP_FOCAL_Q_ART_WORD + 1), &out[1]);
#endif
    /* IMAGE SIZE's stock and aspect-mod records carry artwork only (their
     * caption words are empty): show the size class instead of an empty tile
     * when that artwork cannot be drawn. */
    if (!out[0].kind && !out[1].kind && setting == XPP_SETP_PIXEL && value) {
        FM_XppQ_copyCaption(value <= XPP_FOCAL_Q_PIXEL_L_LAST ? "L" :
                   value <= XPP_FOCAL_Q_PIXEL_M_LAST ? "M" : "S",
                   out[0].text.utf8, sizeof out[0].text.utf8);
        if (out[0].text.utf8[0]) out[0].kind = FOCALIZED_Q_VALUE_TEXT;
    }
}

static void value_art(const struct menu_table *child, unsigned int setting,
                      unsigned int value, struct Focalized_QArtwork out[2])
{
    value_art_decode(child, setting, value, out);
    /* A value can put its only piece in the second stock artwork word. */
    if (!out[0].kind && out[1].kind == FOCALIZED_Q_VALUE_TEXT) {
        out[0] = out[1];
        memset(&out[1], 0, sizeof out[1]);
    }
    if (out[0].kind == FOCALIZED_Q_VALUE_TEXT)
        FM_XppMenu_singleLine(out[0].text.utf8, sizeof out[0].text.utf8, out[0].text.utf8);
    /* A mod's number beside its badge: the badge is the label piece, the
     * number the piece that changes (and moves in Q's strip). */
    if (out[0].kind == FOCALIZED_Q_VALUE_TEXT && !out[1].kind && out[0].badge) {
        const struct FM_XppQArtwork *logo =
            FM_XppQ_measure(out[0].badge, Q_BADGE_HEIGHT, FM_XPP_Q_INK_ALL);
        struct Focalized_QArtwork badge;
        memset(&badge, 0, sizeof badge);
        badge.id = out[0].badge;
        badge.height = Q_BADGE_HEIGHT;
        /* A mod logo is a plate filling its canvas: no ink to measure. */
        if (logo->drawable) {
            badge.width = logo->width;
            badge.left = logo->left;
            badge.ink = logo->ink;
            badge.kind = FOCALIZED_Q_VALUE_VECTOR;
            badge.gap = XPP_FOCAL_Q_VALUE_GAP;
            FM_XppQ_recordArtwork(badge.id);
            out[1] = out[0];
            out[1].id = 0;
            out[1].badge = 0;
            /* The number in the piece stock's digits fill. */
            out[1].height = q_grid.icon_size;
            out[1].left = Q_DIGIT_TOP;
            out[1].ink = Q_DIGIT_HEIGHT;
            {
                const unsigned int drawn = (badge.ink ? badge.ink : badge.width) + badge.gap;
                const unsigned int tile = q_grid.tile_width;
                out[1].room = (unsigned short)(tile > drawn + 2u * Q_TILE_MARGIN ?
                                               tile - drawn - 2u * Q_TILE_MARGIN : 0u);
            }
            out[0] = badge;
        }
    }
    /* A text value's Q glyph is optional, separate from the held value. */
    if (out[0].kind == FOCALIZED_Q_VALUE_TEXT && !out[1].kind && out[0].id &&
        FM_XppQ_measure(out[0].id, XPP_QUICK_TEXT_ICON_HEIGHT, FM_XPP_Q_INK_ALL)->drawable) {
        out[1].width = FM_XppQ_measure(out[0].id, XPP_QUICK_TEXT_ICON_HEIGHT,
                                       FM_XPP_Q_INK_ALL)->width;
        out[1].id = out[0].id;
        out[1].height = XPP_QUICK_TEXT_ICON_HEIGHT;
        out[1].kind = FOCALIZED_Q_VALUE_VECTOR;
        out[1].gap = XPP_QUICK_TEXT_GAP;
    }
    space_pieces(out);
}

/* Artwork the page draws takes the Q value palette, the body's overrides
 * included. */
static void record_pieces(const struct Focalized_QArtwork pieces[2])
{
    unsigned int index;
    for (index = 0; index < 2; ++index)
    {
        if (pieces[index].kind == FOCALIZED_Q_VALUE_VECTOR) FM_XppQ_recordArtwork(pieces[index].id);
        if (pieces[index].overlay) FM_XppQ_recordArtwork(pieces[index].overlay);
    }
}

void Focalized_qValueArtwork(unsigned int setting, unsigned int key,
                             struct Focalized_QArtwork out[2])
{
    if (!setting) {
        memset(out, 0, 2 * sizeof *out);
        return;
    }
    if (!Focalized_qBodyOverride(setting, key, out))
        value_art(setting_child(setting), setting, key, out);
    /* The value strip draws the tile stock holds: stock's template plate and
     * red outline are hidden there and its black paint is the ink, as stock's
     * own Q screen draws that value. The other tiles keep their plates, as
     * stock draws them on the tile face. */
    for (unsigned int piece = 0; piece < 2; ++piece)
        if (out[piece].kind == FOCALIZED_Q_VALUE_VECTOR &&
            (out[0].kind != FOCALIZED_Q_VALUE_TEXT || !out[0].id))
            out[piece].paint_set = Focalized_qValuePaintSet();
    record_pieces(out);
}

/* The tone-curve mod's tile values (weak: a card without it has none). */
extern int FM_XppQ_toneValues(signed char out[2]) __attribute__((weak));

/* ---- The Q screen's data ---------------------------------------------- */

unsigned int Focalized_qFocused(void)
{
    return menu_node.row & (Q_TILES - 1u);
}

void Focalized_qTitle(unsigned int tile, struct Focal_Row *out)
{
    struct menu_table *table = q_table();
    const struct menu_table *child = tile_child(table, tile);
    unsigned int word = 0;
    if (!out) return;
    memset(out, 0, sizeof *out);
    if (child) {
#ifdef XPP_QUICK_VALUE_ICON_WORD0
        word = table->resources[tile].words[0];
#else
        const struct menu_resource *record =
            value_record(child, q_value(child->property));
        word = record ? record->words[XPP_FOCAL_Q_TITLE_WORD] :
            child->resources[0].words[XPP_FOCAL_Q_TITLE_WORD];
#endif
    }
    if (!word) {
        /* A mod-owned slot: the owner names what its tile shows. */
        int owner = xpp_menu_assigned(1, tile);
        const char *label = owner >= 0 ? xpp_menu_entry_title((unsigned int)owner) : 0;
        if (label) FM_XppQ_copyCaption(label, out->label.utf8, sizeof out->label.utf8);
        return;
    }
    (void)title_text(word, &out->label);
}

void Focalized_qRead(struct Focalized_QContent *out)
{
    struct menu_table *table = q_table();
    unsigned int tile;
    if (!out) return;
    memset(out, 0, sizeof *out);
    out->text_size = XPP_QUICK_TEXT_SIZE;
    out->focused = Focalized_qFocused();
    for (tile = 0; tile < Q_TILES; ++tile) {
        const struct menu_table *child = tile_child(table, tile);
        const unsigned int setting = child ? child->property : 0;
        unsigned int value = setting ? q_value(setting) : 0;
        int override = 0;
        if (setting) override = Focalized_qBodyOverride(setting, value, out->tiles[tile]);
        if (setting && !override) value_art(child, setting, value, out->tiles[tile]);
        /* The empty choice is drawn as such; a tile blank for any other
         * reason stays blank, so it shows as the fault it is. */
        if (setting == XPP_FOCAL_Q_PROP_NONE) {
            memset(out->tiles[tile], 0, sizeof out->tiles[tile]);
            out->tiles[tile][0].kind = FOCALIZED_Q_VALUE_EMPTY;
        }
        /* The tone-curve entry's live summary: its values, not its text. */
        if (child && &FM_XppQ_toneValues &&
            FM_XppMenu_quickIsLiveSummary(child->resources[0].words[XPP_FOCAL_Q_ART_WORD + 1]) &&
            FM_XppQ_toneValues(out->tiles[tile][0].tone)) {
            signed char tone[2] = {out->tiles[tile][0].tone[0], out->tiles[tile][0].tone[1]};
            memset(out->tiles[tile], 0, sizeof out->tiles[tile]);
            out->tiles[tile][0].kind = FOCALIZED_Q_VALUE_TONE;
            out->tiles[tile][0].tone[0] = tone[0];
            out->tiles[tile][0].tone[1] = tone[1];
        }
        record_pieces(out->tiles[tile]);
        /* Stock dims a tile whose setting another setting holds, and one its
         * own rule overrides. */
        out->held[tile] = (unsigned char)(tile_state(tile) == 1u || tile_state(tile) == 2u ||
                                          override != 0);
    }
    Focalized_qTitle(out->focused, &out->title);
    out->hints[0] = (struct Focal_FooterHint){
        FOCAL_FOOTER_GLYPH_INLINE, X70_ICON_DIAL_RIGHT, "SET"};
    out->hints[1] = (struct Focal_FooterHint){
        FOCAL_FOOTER_GLYPH_CONFIRM, 0, "END"};
}

void Focalized_QValues(unsigned int tile, struct Focalized_QValues *out)
{
    const struct menu_table *child = tile_child(q_table(), tile);
    unsigned int row, count = 0, current = FOCALIZED_Q_VALUES;
    if (!out) return;
    memset(out, 0, sizeof *out);
    if (!child) return;
    /* Stock can publish a copy of the value table. Its tagged resources
     * still identify the entry that owns the dial's displayed summary. */
    if (FM_XppMenu_quickIsLiveSummary(child->resources[0].words[XPP_FOCAL_Q_ART_WORD + 1]))
        return;
    out->setting = child->property;
    const unsigned int value = q_value(child->property);
    /* The request is the same property/key availability query stock uses to
     * populate its menu nodes. */
    for (row = 0; row < XPP_FOCAL_Q_MAX_VALUES; ++row) {
        const unsigned int key = (unsigned int)child->rows[row].key;
        if (key == XPP_MENU_ROW_END) break;
        if (key == value) current = count;
        else if ((menucom_request(child->property, key) & 0xffu) >= 2u) continue;
        out->keys[count++] = key;
    }
    out->count = count;
    out->current = current < FOCALIZED_Q_VALUES ? current : count;
}

void Focalized_qFocus(unsigned int tile)
{
    if (tile < Q_TILES) Focalized_qBodyFocus(tile);
}

int Focalized_qAdjust(int direction)
{
    return direction ? Focalized_qBodyAdjust(direction) : 0;
}
