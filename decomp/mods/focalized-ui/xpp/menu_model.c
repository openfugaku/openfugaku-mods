#include "iq_provider.h"
#include "stock_text.h"
/* The X-T20 2.11 stock REC menu as Focal rows: its tabs (IMAGE QUALITY,
 * AF/MF, SHOOTING, FLASH, MOVIE, SET-UP), each tab's title and rows, and
 * each row's current value as stock captions it.
 *
 * Stock keeps the menu as tables (menu_table_by_key, by table ID). A tab uses the
 * stock ID in the target's tab list; its rows are {key, child} pairs ending at the row-end key,
 * with a resource record per row: word 0 is the tab title (the same on every
 * row), word 1 the row caption. A row whose child table carries a setting
 * property shows that setting's current value, captioned by the value's
 * record word 2 (menu_value_resource, which also searches nested tables).
 * Rows opening a group of rows (AF SETTING, the SET-UP groups) have none.
 *
 * Read-only: values are applied by the pages that edit them. */
#include "xpp_focal_menu.h"
#include "../xt20_lut_ui.h"
#include "row_artwork.h"
#include "xpp_focal_body.h"
#include "xt20_crumbs.h"
#include "focal_components.h"
#include "fm_features.h"
#include "xpp_menu_entries.h"
#include "xpp_gl.h"
#if XPP_FOCAL_HAS_MY_MENU
#include "xpp_menu_my_menu.h"
#endif
#include "xpp_menu_cursor.h"
#include "xpp_menu_lists.h"
#include "xpp_menu_layout.h"
#include "editor_math.h"
#include "sections.h"
#include "text_fields.h"
#ifdef FM_XPP_NATIVE_FOCAL_MENU
#include "../MenuStack.h"
#endif
#include "fm_focal_host.h"
#include "../../lib/custom-settings/include/fm_custom_setting.h"
#include <limits.h>
#include <stddef.h>
#include <string.h>

/* Every row leading icon Focal's own lists hand out, by id: the Fn chooser,
 * the Q lists and the value lists show them in the row's icon column, where
 * stock's menu palette draws them as ink the row colors. Track resource
 * indices so a long chooser leaves room for icons from other screens. */
/* The resource bank is encoded in the high byte of an icon ID. */
enum { ROW_ICON_RESOURCE_BASE = 0xffu << 24 };
static unsigned int row_icons[(XPP_FOCAL_ROW_ICON_INDEX_LIMIT + 31u) / 32u];
static const unsigned int stock_quality_icons[] = XPP_FOCAL_QUALITY_FN_ICONS;

int FM_XppFocal_rowIconArtwork(unsigned int id)
{
    /* IMAGE QUALITY uses the same ink-only badges in its value cell and
     * picker. Classify them before either surface can cache the artwork. */
    for (unsigned int i = 0; id && i < sizeof stock_quality_icons / sizeof stock_quality_icons[0]; ++i)
        if (stock_quality_icons[i] == id) return 1;
    const unsigned int index = id - ROW_ICON_RESOURCE_BASE;
    return index < XPP_FOCAL_ROW_ICON_INDEX_LIMIT &&
        (row_icons[index / 32u] & (1u << (index % 32u)));
}

void FM_XppFocal_recordRowIcon(unsigned int id)
{
    const unsigned int index = id - ROW_ICON_RESOURCE_BASE;
    if (index < XPP_FOCAL_ROW_ICON_INDEX_LIMIT)
        row_icons[index / 32u] |= 1u << (index % 32u);
}

extern void FM_XppFocal_menuInvalidate(void);
extern void FM_XppFocal_menuPickedOption(unsigned int key, unsigned int rows, unsigned int row);
extern void FM_XppFocal_menuPickedOptionClosed(void);

/* focalized-ui/xt20_tone_curve.c: the tone-curve mod's row opens Focal's full screen (weak). */
extern int Focalized_xt20ToneCurveOpen(unsigned int key) __attribute__((weak));
extern int FM_InternalBackupMenu_activate(const struct xpp_menu_item *item, int event)
    __attribute__((weak));
extern int FM_HideFilms_toggleRow(const struct xpp_menu_item *item, int event)
    __attribute__((weak));
extern int recipes_carries_setting(unsigned int setting) __attribute__((weak));
extern int FM_CustomSettings_hasRow(const void *row) __attribute__((weak));
extern int FM_CustomSetting_controlled(unsigned int id) __attribute__((weak));
/* The combined editor replaces the two stock tone settings. */
extern const struct xpp_menu_item tone_curve_item __attribute__((weak));
extern const struct xpp_menu_item bug_report_item __attribute__((weak));
extern int FM_ReportFocalRequest(void) __attribute__((weak));
extern int FM_FocalEditorLive_open(void) __attribute__((weak));
extern int FM_FocalEditorLive_isRow(const void *table, unsigned int key) __attribute__((weak));
/* The stock-quality row icons the Fn chooser's IMAGE QUALITY list carries
 * (0xff000435..0xff000439: FINE, NORMAL, FINE+RAW, NORMAL+RAW, RAW), and the
 * ULTRAFINE icons jpeg-max adds (weak: a card without it has no such keys). */
extern char fm_stock_icon_ultrafine_fn__xpp_icon_id[] __attribute__((weak));
extern char fm_stock_icon_ultrafine_raw_fn__xpp_icon_id[] __attribute__((weak));
/* menu-stock-choices: the extra key the quality choice holds now (weak). */
extern int xpp_menu_stock_extra(unsigned int setting, unsigned int *key) __attribute__((weak));

enum {
    /* Only the relocated Fn chooser can use the full stock-plus-mod capacity. */
    XPP_FOCAL_FN_CHOOSER_MAX_ROWS = XPP_STOCK_FUNC_ROWS + XPP_MENU_ENTRIES,
    XPP_FOCAL_OPTION_MAX_ROWS = (XPP_FOCAL_FN_CHOOSER_MAX_ROWS > XPP_FOCAL_MENU_MAX_ROWS ?
                            XPP_FOCAL_FN_CHOOSER_MAX_ROWS : XPP_FOCAL_MENU_MAX_ROWS),
    XPP_FOCAL_MENU_PROBE_ROWS = 32, /* rows of the first tab the probe copies */
};

/* The I.Q. live picker (xt20_image_quality.c): the shared tree's rows of
 * FILM SIMULATION and WHITE BALANCE are its options (xpp_focal_menu.h). */

extern int FM_XppFocal_editorForTable(unsigned int table_id,
                                        const struct Focal_Editor **out);
/* Stock's menu state: its mode (REC 3, PLAY 4, SET-UP 5) and open byte. */
extern volatile unsigned char ui_mode, menu_open;

/* Focal owns rows and sections in REC (3) and SET-UP's mode (5) only, and only
 * while stock's menu is open beneath the page: the stock setter applies values
 * through its own menu state. Never PLAY, the updater or JIG. */
int FM_XppFocal_menuOwnMode(void)
{
    return menu_open && (ui_mode == XPP_UI_MODE_REC || ui_mode == XPP_UI_MODE_SETUP_REC);
}

/* What tests read: per tab its row count and title, and the first tab's rows. */
struct FM_XppFocalMenuModelProbe {
    unsigned int ready, error, tabs;
    unsigned int rows[XPP_FOCAL_MENU_TAB_CAPACITY];
    unsigned int valued[XPP_FOCAL_MENU_TAB_CAPACITY]; /* rows with a current value */
    char titles[XPP_FOCAL_MENU_TAB_CAPACITY][48];
    /* MY MENU's table (key 52) as last counted: raw rows, first row key and child. */
    char labels[XPP_FOCAL_MENU_PROBE_ROWS][40];
    char values[XPP_FOCAL_MENU_PROBE_ROWS][40];
    unsigned int value_vectors[XPP_FOCAL_MENU_PROBE_ROWS]; /* the value's own artwork id, 0 for text */
};
struct FM_XppFocalMenuModelProbe FM_XppFocal_menuModelProbe;

struct xpp_focal_child_page {
    const struct menu_table *table, *preview;
    unsigned int key, kind, raw_rows;
    unsigned char stock_values;
    struct Focal_Text title;
};
static struct xpp_focal_child_page xpp_focal_child;
/* The section page a value list opened over: it stays on screen beneath it. */
static struct xpp_focal_child_page xpp_focal_covered;

/* The Focal rail keeps the MY MENU slot even when it has no items. */
unsigned int FM_XppFocal_menuTabCount(void)
{
    return FM_XppMenu_tabCount();
}

extern __attribute__((long_call)) struct menu_table *menu_table_by_key(unsigned int key);

int FM_XppFocal_menu_is_tab(const void *table, unsigned int tab)
{
    if (!table) return 0;
    if (table == FM_XppStock_tabTable(tab)) return 1;
#ifdef FM_SETTINGS_NAMED_DOCUMENTS
    if (tab == XPP_FOCAL_MENU_MY_TAB && table == menu_table_by_key(XPP_MY_MENU_KEY))
        return 1;
#endif
    return 0;
}

unsigned int FM_XppFocal_menuRowCount(unsigned int tab)
{
    return FM_XppStock_tabUsedRows(tab);
}

int FM_XppFocal_menuTabTitle(unsigned int tab, char *out, unsigned int capacity)
{
    return FM_XppMenu_tabTitle(tab, out, capacity);
}

/* ---- Value words: text and artwork -------------------------------------- */

/* The aspect mod's IMAGE SIZE badges (weak: a card without the mod keeps the
 * stock nine-choice table) and IMAGE QUALITY's icons, as its Fn chooser draws
 * them: the stock record's own row icon for FINE, NORMAL, FINE+RAW,
 * NORMAL+RAW and RAW, and jpeg-max's ULTRAFINE icons for keys 6 and 7 when
 * that mod is on the card. */
extern char FM_XppImageSize_l_badge__xpp_icon_id[] __attribute__((weak));
extern char FM_XppImageSize_m_badge__xpp_icon_id[] __attribute__((weak));
extern char FM_XppImageSize_s_badge__xpp_icon_id[] __attribute__((weak));

static unsigned int xpp_focal_pixel_size_icon(unsigned int size)
{
    switch (size) {
    case 0: return (unsigned int)FM_XppImageSize_l_badge__xpp_icon_id;
    case 1: return (unsigned int)FM_XppImageSize_m_badge__xpp_icon_id;
    case 2: return (unsigned int)FM_XppImageSize_s_badge__xpp_icon_id;
    default: return 0;
    }
}

static unsigned int xpp_focal_quality_icon(unsigned int key)
{
    if (key < sizeof stock_quality_icons / sizeof stock_quality_icons[0])
        return stock_quality_icons[key];
    switch (key) {
    case 6:
        FM_XppFocal_recordRowIcon((unsigned int)fm_stock_icon_ultrafine_fn__xpp_icon_id);
        return (unsigned int)fm_stock_icon_ultrafine_fn__xpp_icon_id;
    case 7:
        FM_XppFocal_recordRowIcon((unsigned int)fm_stock_icon_ultrafine_raw_fn__xpp_icon_id);
        return (unsigned int)fm_stock_icon_ultrafine_raw_fn__xpp_icon_id;
    default: return 0;
    }
}

/* The quality key the row shows: the extra key the choice holds while one is
 * current, else the stock key. */
static unsigned int xpp_focal_quality_shown(unsigned int stock_key)
{
    unsigned int extra;
    if (xpp_menu_stock_extra && xpp_menu_stock_extra(XPP_FOCAL_Q_PROP_QUALITY, &extra)) return extra;
    return stock_key;
}

static const unsigned int iso_auto_last_slot_properties[] = {
    XPP_SETP_AUTO3_BASE, XPP_SETP_AUTO3_MAX, XPP_SETP_AUTO3_SHUTTER,
};

static unsigned int xpp_focal_iso_slot_property(unsigned int key, unsigned int field)
{
    if (key < XPP_FOCAL_Q_ISO_AUTO_FIRST || key > XPP_FOCAL_Q_ISO_AUTO_LAST ||
        field >= sizeof iso_auto_last_slot_properties / sizeof iso_auto_last_slot_properties[0])
        return 0;
    return iso_auto_last_slot_properties[field] - (XPP_FOCAL_Q_ISO_AUTO_LAST - key);
}

/* Test the published section table so layout-owned pages inherit their
 * children's marks as well as pages with declared parents. */
static int xpp_focal_row_custom(const struct menu_table *table, unsigned int raw,
                           unsigned int depth)
{
    const struct menu_table *child = (const struct menu_table *)table->rows[raw].child;
    if (child && recipes_carries_setting &&
        recipes_carries_setting(child->property)) return 1;
    if (XPP_SETP_PHOTOMETRY && child && child->property == XPP_SETP_PHOTOMETRY && FM_CustomSetting_controlled &&
        FM_CustomSetting_controlled(FM_CUSTOM_SETTING_ID_photometry))
        return 1;
    if (FM_CustomSettings_hasRow || &tone_curve_item) {
        const struct xpp_menu_item *item = xpp_menu_item_of_row_key(table->rows[raw].key);
        if (item && item == &tone_curve_item && recipes_carries_setting &&
            recipes_carries_setting(XPP_SETP_HIGHLIGHT)) return 1;
        /* An opener with a value has a caption-only child in the stock
         * table. Use the page the menu engine will actually open. */
        /* Only the row the enrolled value is declared on carries the mark: a
         * mod that takes over another setting's row through setup_after_key
         * (D RANGE PRIORITY on DYNAMIC RANGE) marks its own row, not the stock
         * row it overrides. */
        if (item && item->key == (int)table->rows[raw].key &&
            FM_CustomSettings_hasRow && FM_CustomSettings_hasRow(item)) return 1;
        if (item && (item->page || item->open_page))
            child = xpp_menu_item_page_table(item);
    }
    if (depth && child && child->rows && child->property == XPP_FOCAL_SECTION_PROPERTY)
        for (unsigned int row = 0, count = FM_XppStock_rawRows(child); row < count; ++row)
            if (xpp_focal_row_custom(child, row, depth - 1u)) return 1;
    return 0;
}

int FM_XppFocal_menuRow(unsigned int tab, unsigned int row, struct Focal_Row *out)
{
    unsigned int raw = FM_XppStock_tabStaticRaw(tab, row);
    return raw != ~0u && FM_XppStock_tabRow(FM_XppStock_tabTable(tab), tab, raw, out);
}

/* ---- Row states without stock's cursor (X70 model) ----------------------
 *
 * Stock fills its node's row states when it enters a table: for
 * every row, menucom_request(table property, row key), stored per row
 * (emulator write watch, focal-x70-model rs1). 0 and 1 are selectable, 2 is
 * shown disabled and 3 hidden. menucom_request writes only its own scratch
 * copy of the settings (no persisted state) and runs here on the UI task, as
 * stock's own calls do; lib/menu answers it for mod rows. Focal asks the same
 * question for any tab, so it greys and hides rows without moving stock's
 * cursor. Refreshed when a tab is shown again or a value changed. */
extern unsigned int menucom_request(unsigned int property, unsigned int value);
void FM_XppFocal_menuStatesInvalidate(void) { FM_XppStock_invalidateTabs(); }

static unsigned int xpp_focal_row_states(const struct menu_table *table, unsigned int count,
                                     int my, unsigned char *states, unsigned short *map)
{
    return FM_XppMenu_visibleRows(table, count, my ? XPP_FOCAL_MENU_MY_EMPTY_KEY : ~0u,
                                  states, map);
}

unsigned int FM_XppFocal_menuOwnRowCount(unsigned int tab) { return FM_XppMenu_rowCount(tab); }
unsigned int FM_XppFocal_menuOwnRawRows(unsigned int tab) { return FM_XppStock_tabRawCount(tab); }

unsigned int FM_XppFocal_menuOwnRaw(unsigned int tab, unsigned int row)
{
    return FM_XppStock_tabRawIndex(tab, row);
}

int FM_XppFocal_menuOwnSelectable(unsigned int tab, unsigned int row)
{
    return FM_XppMenu_rowEnabled(tab, row);
}

unsigned int FM_XppFocal_menuOwnRowOfRaw(unsigned int tab, unsigned int raw)
{
    return FM_XppStock_tabVisibleIndex(tab, raw);
}

unsigned int FM_XppFocal_menuChildPageSize(void)
{
    const struct menu_table *table = xpp_focal_child.preview ? xpp_focal_child.preview : xpp_focal_child.table;
    return table && table->rows_per_page ? table->rows_per_page : XPP_FOCAL_MENU_ROWS_PER_PAGE;
}

/* Row `visible_row` of `tab` as Focal shows it: Focal's own row-state map
 * (hidden rows left out, disabled rows greyed), whatever table stock has open. */
/* Read the whole menu once into the probe (UI task, after start). */
int FM_XppFocal_menuModelPrepare(void)
{
    struct FM_XppFocalMenuModelProbe *probe = &FM_XppFocal_menuModelProbe;
    struct Focal_Row row;
    unsigned int tab, index;
    memset(probe, 0, sizeof *probe);
    for (tab = 0; tab < XPP_FOCAL_MENU_FIXED_TABS; ++tab) {
        unsigned int count = FM_XppFocal_menuRowCount(tab);
        if (!count) {
            probe->error = 1u + tab;
            return 0;
        }
        probe->rows[tab] = count;
        if (!FM_XppFocal_menuTabTitle(tab, probe->titles[tab], sizeof probe->titles[tab])) {
            probe->error = 0x10u + tab;
            return 0;
        }
        for (index = 0; index < count; ++index) {
            if (!FM_XppFocal_menuRow(tab, index, &row)) {
                probe->error = 0x100u + tab * 0x20u + index;
                return 0;
            }
            probe->valued[tab] += row.value.utf8[0] != 0;
            if (tab == 0 && index < XPP_FOCAL_MENU_PROBE_ROWS) {
                memcpy(probe->labels[index], row.label.utf8, sizeof probe->labels[index] - 1u);
                memcpy(probe->values[index], row.value.utf8, sizeof probe->values[index] - 1u);
                probe->value_vectors[index] = row.value_vector;
            }
        }
        ++probe->tabs;
    }
    probe->ready = 1;
    return 1;
}

unsigned int FM_XppFocal_menuVisibleRowProperty(unsigned int tab, unsigned int row)
{
    const unsigned int raw = FM_XppStock_tabRawIndex(tab, row);
    return raw == ~0u ? 0 : FM_XppStock_setting(FM_XppStock_tabTable(tab), raw);
}

/* The tab that row `row` of stock's tab list opens, or -1 (a row
 * past the list's end). Stock's tab list is its own table, in its own order. */
int FM_XppFocal_menuTabOfListRow(const void *list, unsigned int row)
{
    return FM_XppStock_tabOfListRow(list, row);
}

/* ---- The aspect mod's size-only IMAGE SIZE list --------------------------
 *
 * lib/menu-stock-choices/image-size-xt3/xpp/stock_image_size.c repoints stock's pixel tables at three
 * L/M/S rows whose records are artwork only (word 2 is an XPP_ICON id) and
 * projects their presented keys onto the stock size/aspect property. It is the
 * one label-less table Focal lists itself: each row shows a size class and
 * its badge. The Fn chooser also uses the dimensions for the current ratio
 * from the aspect mod's tables (lib/shape-state). */
struct xpp_focal_shape_ratio { unsigned short width, height; };
extern int image_size_dimensions(int size, struct xpp_focal_shape_ratio ratio,
                                 unsigned int *width, unsigned int *height)
    __attribute__((weak));
extern struct xpp_focal_shape_ratio shape_aspect_ratio_current(void) __attribute__((weak));

static char *xpp_focal_put_unsigned(char *out, unsigned int value)
{
    char digits[10];
    unsigned int count = 0;
    do { digits[count++] = (char)('0' + value % 10u); value /= 10u; } while (value);
    while (count) *out++ = digits[--count];
    return out;
}

/* A row's dimensions for the current ratio, "6000×4000"; 0 when the mod's
 * tables are not linked or the size is outside them (the badge stays). */
int FM_XppFocal_pixelSizeLabel(unsigned int size, char *out, unsigned int capacity)
{
    unsigned int width = 0, height = 0;
    char *end;
    if (!out || capacity < 14u || !image_size_dimensions || !shape_aspect_ratio_current)
        return 0;
    if (!image_size_dimensions((int)size, shape_aspect_ratio_current(), &width, &height) ||
        !width || !height)
        return 0;
    end = xpp_focal_put_unsigned(out, width);
    *end++ = (char)0xc3; *end++ = (char)0x97;   /* U+00D7 MULTIPLICATION SIGN */
    end = xpp_focal_put_unsigned(end, height);
    *end = 0;
    return (unsigned int)(end - out) + 1u <= capacity;
}

/* What tests read about the size-only IMAGE SIZE list's rows. */
struct FM_XppFocalPixelSizeProbe {
    unsigned int ready, count, ratio_width, ratio_height;
    unsigned int icons[XPP_IMAGE_SIZE_STOCK_SIZES];
    char labels[XPP_IMAGE_SIZE_STOCK_SIZES][24];
};
struct FM_XppFocalPixelSizeProbe FM_XppFocal_pixelSizeProbe;

/* The aspect mod's presented size table: the stock pixel property with exactly
 * the three L/M/S keys and artwork in place of row captions. */
static int xpp_focal_pixel_size_table(const struct menu_table *table)
{
    unsigned int row;
    if (!table || !table->rows || !table->resources ||
        table->property != XPP_SETP_PIXEL)
        return 0;
    for (row = 0; row < XPP_IMAGE_SIZE_STOCK_SIZES; ++row) {
        if ((unsigned int)table->rows[row].key != XPP_IMAGE_SIZE_FIRST_PROJECTION_KEY + row ||
            table->rows[row].child ||
            (table->resources[row].words[XPP_FOCAL_MENU_OPTION_WORD] >> 24) != 0xffu)
            return 0;
    }
    return (unsigned int)table->rows[XPP_IMAGE_SIZE_STOCK_SIZES].key == XPP_MENU_ROW_END;
}

int FM_XppFocal_menuStockValues(const void *address, unsigned int key)
{
    const struct menu_table *table = address;
    return table && table->id == key &&
        FM_XppStock_childKind(table, key) == FM_XPP_CHILD_STOCK_VALUES;
}

/* The table a row opens, or 0. */
static const struct menu_table *xpp_focal_row_child(FM_MenuId id)
{
    const struct menu_table *table;
    unsigned int raw;
    if (!FM_XppMenu_sectionLocation(id, &table, &raw) || !table ||
        raw >= FM_XppStock_tableRows(table))
        return 0;
    return (const struct menu_table *)table->rows[raw].child;
}

extern unsigned int FM_XppFocal_mountFocalLength(unsigned int lens);

/* The editor table a row opens (DATE/TIME, TIME DIFFERENCE, INTERVAL TIMER, FOCAL LENGTH),
 * or 0 when the row opens no editor. */
unsigned int FM_XppFocal_menuEditorRow(FM_MenuId id)
{
    const struct menu_table *child = xpp_focal_row_child(id);
    return child && FM_XppFocal_editorForTable(child->id, 0) ? child->id : 0u;
}

/* ---- Section pages Focal owns (X70 model) -------------------------------
 *
 * OK on a row that opens a section page lists that page's rows itself: stock
 * stays at its tab, so the whole walk is instant. Every level remembers its
 * table, focus, raw row and scroll position, so BACK returns to the row it was
 * opened from; the table the opening row gave it is checked against its ID on
 * every use. */
struct xpp_focal_level {
    const struct menu_table *table;
    const struct xpp_menu_item *opener;
    unsigned int tab, key, kind, row, top, raw_rows, raw_row;
};
static struct xpp_focal_level xpp_focal_levels[XPP_FOCAL_LEVEL_MAX];
/* The raw row of each level's parent table that opens it (stock's path). */
static unsigned int xpp_focal_level_entry[XPP_FOCAL_LEVEL_MAX];
static unsigned int xpp_focal_level_depth;
/* The tab rows a section was opened from. */
static unsigned int xpp_focal_level_tab_row, xpp_focal_level_tab_top;
/* The top level's visible rows and stock's row states for them. */
static unsigned int xpp_focal_level_rows;
static unsigned char xpp_focal_level_state[XPP_FOCAL_MENU_MAX_ROWS];
static unsigned short xpp_focal_level_map[XPP_FOCAL_MENU_MAX_ROWS];
/* ---- The ISO list's stock preview transaction --------------------------
 *
 * Stock's ISO list (table 225, property 0x220) applies the highlighted row
 * through its own setter as the cursor moves, keeps one settings snapshot
 * (bank 1, taken when a page opens) and puts it back when BACK closes the
 * list; OK commits the row (emulator, stock boot: opening at 200, DOWN to
 * L100 changed the ISO bank byte and BACK restored it; OK kept it and closed
 * the list; highlighting AUTO1 applied AUTO1 and its editor page kept it).
 * Focal presents the table as an owned page because the AUTO rows open the
 * shared ISO AUTO editor, so the page needs the same apply-on-move. The other
 * previewing pages and the body's own value lists take their class from
 * xpp_focal_list_preview_fact. */
static unsigned int xpp_focal_page_preview_property;
static unsigned int xpp_focal_page_preview_opening;
static unsigned int xpp_focal_page_preview_depth;
static unsigned int xpp_focal_page_preview_cancel;
static int xpp_focal_commit_value(unsigned int property, unsigned int key, int previewed);
static void xpp_focal_page_preview_close(void);
/* The level's own table, as the row that opened it gave it (stock's ID lookup
 * only answers the REC tabs): it must still be that table. */
static const struct menu_table *xpp_focal_level_table(void)
{
    const struct xpp_focal_level *level;
    if (!xpp_focal_level_depth) return 0;
    level = &xpp_focal_levels[xpp_focal_level_depth - 1u];
    if (!level->table || level->table->id != level->key ||
        !level->table->rows || !level->table->resources)
        return 0;
    return level->table;
}

/* Load the top level's rows and row states (menucom_request answers as
 * stock's own node asks for its table); 0 when the table is gone. */
static int xpp_focal_level_load(void)
{
    const struct menu_table *table;
    struct xpp_focal_level *level;
    if (!xpp_focal_level_depth) return 0;
    table = xpp_focal_level_table();
    if (!table) return 0;
    level = &xpp_focal_levels[xpp_focal_level_depth - 1u];
    xpp_menu_set_focal_page_opener(level->opener);
    level->raw_rows = FM_XppStock_tableRows(table);
    if (!level->raw_rows) return 0;
    xpp_focal_level_rows = xpp_focal_row_states(table, level->raw_rows, 0,
                                      xpp_focal_level_state, xpp_focal_level_map);
    if (level->row >= xpp_focal_level_rows) level->row = xpp_focal_level_rows ? xpp_focal_level_rows - 1u : 0u;
    if (xpp_focal_level_rows && xpp_focal_level_state[xpp_focal_level_map[level->row]] == FM_XppMenu_DISABLED &&
        xpp_menu_focal_table_kind(table) == XPP_MENU_FOCAL_PAGE)
        for (unsigned int row = 0; row < xpp_focal_level_rows; ++row)
            if (xpp_focal_level_state[xpp_focal_level_map[row]] != FM_XppMenu_DISABLED) {
                level->row = row;
                break;
            }
    level->raw_row = xpp_focal_level_rows ? xpp_focal_level_map[level->row] : 0u;
    return 1;
}

void FM_XppFocal_menuSectionRefresh(void)
{
    if (xpp_focal_level_depth) (void)xpp_focal_level_load();
}

void FM_XppFocal_menuSectionReset(void)
{
    /* Leaving the page without OK cancels the preview, as stock's popup does. */
    xpp_focal_page_preview_close();
    xpp_focal_level_depth = 0;
    xpp_focal_level_rows = 0;
    xpp_menu_set_focal_page_opener(0);
}

void FM_XppFocal_menuSectionTopSet(unsigned int top)
{
    if (xpp_focal_level_depth) xpp_focal_levels[xpp_focal_level_depth - 1u].top = top;
}

/* The owned level as the screen shows it: 0 when none. */
int FM_XppFocal_menuSectionActive(void)
{
    return xpp_focal_level_depth != 0;
}

int FM_XppFocal_menuSectionLevel(struct FM_XppFocalSectionLevel *out)
{
    const struct menu_table *table;
    struct xpp_focal_level *level;
    if (!out) return 0;
    memset(out, 0, sizeof *out);
    if (!xpp_focal_level_depth) return 0;
    table = xpp_focal_level_table();
    if (!table) return 0;
    level = &xpp_focal_levels[xpp_focal_level_depth - 1u];
    out->tab = xpp_focal_levels[0].tab;
    out->key = level->key;
    out->row = level->row;
    out->top = level->top;
    out->raw_rows = level->raw_rows;
    out->raw_row = level->raw_row;
    out->rows = xpp_focal_level_rows;
    out->page_size = table->rows_per_page ? table->rows_per_page : XPP_FOCAL_MENU_ROWS_PER_PAGE;
    out->tab_row = xpp_focal_level_tab_row;
    out->tab_top = xpp_focal_level_tab_top;
    return 1;
}

int FM_XppFocal_ownListOpenTable(const struct menu_table *child, unsigned int property,
                                  unsigned int *current);
int FM_XppFocal_ownListOpenItem(const struct xpp_menu_item *item, unsigned int *current);
unsigned int FM_XppFocal_ownListStep(unsigned int row, int step);

extern void menu_setparam(unsigned int property, unsigned int row, unsigned int flags);
extern int menu_exe_dispatch(void);
extern int setp_check_dependencies(unsigned int level, unsigned int property,
                                   unsigned int value);
extern void setp_apply_row(unsigned int property, unsigned int value);
extern void ui_setp_publish_after_apply(void);
extern __attribute__((long_call)) void ui_exe_record(unsigned int command, unsigned int a,
                                                    unsigned int b, unsigned int c,
                                                    unsigned int d);
volatile unsigned int FM_XppFocal_applies[2];

/* What tests read about the last Focal apply: the requested property and row,
 * the setting before and after, and stock's menu state at that moment. */
struct FM_XppFocalApplyProbe {
    unsigned int property, key, before, after, deps;
    unsigned int menu_open, ui_mode, node_key, node_row;
    unsigned int applied, attempts;
};
volatile struct FM_XppFocalApplyProbe FM_XppFocal_applyProbe;

/* The display checklist's child tables describe the two values of each
 * stock checkbox property. */
static unsigned int xpp_focal_display_checkbox(const struct menu_table *table,
                                         const struct menu_table *child)
{
    if (table->id != XPP_FOCAL_MENU_DISPLAY_CUSTOM_TABLE || !child ||
        !child->property || FM_XppStock_tableRows(child) != 2 ||
        child->rows[0].key != XPP_FOCAL_CHECKLIST_ON_KEY ||
        child->rows[1].key != XPP_FOCAL_CHECKLIST_OFF_KEY)
        return 0;
    return child->property;
}

/* The page stock shows as its window of check boxes, DISP. CUSTOM SETTING:
 * the shared MenuChecklist draws it over the page its row was opened from,
 * and every box keeps writing its own stock property (xpp_focal_display_checkbox).
 * `page` is the node the tree lists the page as: the opening row, or one of
 * the window's own rows (which opens no page of its own). */
int FM_XppFocal_menuChecklistPage(FM_MenuId page)
{
    const struct menu_table *table, *section;
    unsigned int raw;
    if (!FM_XppMenu_sectionLocation(page, &table, &raw)) return 0;
    section = FM_XppMenu_rowSection(table, raw);
    return section && section->id == XPP_FOCAL_MENU_DISPLAY_CUSTOM_TABLE;
}

/* Apply one value row through stock's own setter and the commit steps its
 * dispatcher runs, without depending on stock's menu cursor: record the
 * command as stock's OK does (menu_setparam), apply it with the stock applier
 * that reads the recorded flags (setp_apply_row), publish the change and clear
 * the slot so no later dispatcher replays it. 1 when the setting was already
 * there or stock accepted it. */
static int xpp_focal_commit_value(unsigned int property, unsigned int key, int previewed)
{
    if (!property || !FM_XppFocal_menuOwnMode()) return 0;
    const unsigned int fn_slot = property - XPP_FN_PROPERTY;
    const int fn = fn_slot < XPP_FN_PROPERTIES;
    unsigned int request;
    unsigned char slot;
    volatile unsigned char *slot_byte = FM_XppStock_sharedSlot(property, &request, &slot);
    /* Stock reads each slot through its own property. Its setter takes the
     * common Fn chooser property and reads the selected slot separately. */
    if (fn) {
        request = XPP_FN_PROPERTY;
        slot = (unsigned char)fn_slot;
        slot_byte = XPP_UI_INFO_FN_INDEX;
    }
    const unsigned char previous_slot = slot_byte ? *slot_byte : 0;
    if (slot_byte) *slot_byte = slot;
    const int deps = setp_check_dependencies(3u, request, key) ||
        setp_check_dependencies(2u, request, key) ||
        setp_check_dependencies(1u, request, key);
    const unsigned int before = FM_XppStock_settingKey(property);
    FM_XppFocal_applyProbe.property = property;
    FM_XppFocal_applyProbe.key = key;
    FM_XppFocal_applyProbe.before = before;
    FM_XppFocal_applyProbe.menu_open = menu_open;
    FM_XppFocal_applyProbe.ui_mode = ui_mode;
    FM_XppFocal_applyProbe.node_key = menu_node.key;
    FM_XppFocal_applyProbe.node_row = menu_node.row;
    ++FM_XppFocal_applyProbe.attempts;
    FM_XppFocal_applyProbe.deps = (unsigned int)deps;
    unsigned int after = before;
    if (deps && (previewed || before != key)) {
        xt20_crumb(19u, 0u);
        menu_setparam(request, key, XPP_FOCAL_FN_APPLY_FLAGS);
        setp_apply_row(request, key);
        /* Canonical slot properties use stock's generic writer. Refresh
         * exposure inputs from the selected profile before publication. */
        for (unsigned int i = 0;
             i < sizeof iso_auto_last_slot_properties / sizeof iso_auto_last_slot_properties[0]; ++i) {
            const unsigned int last = iso_auto_last_slot_properties[i];
            if (last - property <= XPP_FOCAL_Q_ISO_AUTO_LAST - XPP_FOCAL_Q_ISO_AUTO_FIRST) {
                extern volatile unsigned char input_record_mode;
                extern void ui_apply_available_iso_and_limits(unsigned int mode)
                    __attribute__((long_call));
                ui_apply_available_iso_and_limits(input_record_mode);
                break;
            }
        }
#ifdef XPP_FOCAL_PROP_SHUTTER_VOLUME
        /* Stock hands these two to the shooting task when it leaves the SET-UP
         * mode. Focal also shows their page over the REC mode (a menu opened
         * again on SET UP, a MY MENU row), which has no such step: the shutter
         * kept the sound and volume chosen before. */
        if (property == XPP_FOCAL_PROP_SHUTTER_VOLUME || property == XPP_FOCAL_PROP_SHUTTER_SOUND) {
            extern volatile unsigned char input_record_mode;
            extern void input_apply_shutter_volume(unsigned int mode) __attribute__((long_call));
            extern void input_apply_shutter_sound(unsigned int mode) __attribute__((long_call));
            if (property == XPP_FOCAL_PROP_SHUTTER_VOLUME) input_apply_shutter_volume(input_record_mode);
            else input_apply_shutter_sound(input_record_mode);
        }
#endif
        ui_exe_record(0u, 0u, 0u, 0u, 0u);
        ui_setp_publish_after_apply();
        xt20_crumb(19u, 1u);
        after = FM_XppStock_settingKey(property);
        FM_XppFocal_applyProbe.after = after;
        FM_XppFocal_applyProbe.applied = 1;
    }
    if (slot_byte) *slot_byte = previous_slot;
    return deps && after == key;
}

/* An apply, not a staged preview: the counters name the applies, also when the
 * value a preview already staged needs no write. */
static int xpp_focal_apply_value(unsigned int property, unsigned int key)
{
    const int done = xpp_focal_commit_value(property, key, 0);
    if (done) ++FM_XppFocal_applies[1];
    return done;
}

/* For a value with no list open: another Fn button's function (xpp/fn_setting.c). */
int FM_XppFocal_menuCommitValue(unsigned int property, unsigned int key)
{
    return xpp_focal_apply_value(property, key);
}

/* The same apply for a setting Focal drives outside the list model (the WHITE
 * BALANCE shift grid's axes). */
int FM_XppFocal_menuApplyValue(unsigned int property, unsigned int key)
{
    return xpp_focal_apply_value(property, key);
}

int FM_XppFocal_applyValue(unsigned int property, unsigned int key)
{
    return xpp_focal_apply_value(property, key);
}

/* ---- A stock value list's cursor transaction ---------------------------
 *
 * Stock's list screens apply the value the cursor highlights while the cursor
 * moves; BACK then either puts the opening value back or leaves the
 * highlighted one, depending on the list. The body records which of the three
 * classes each of its lists belongs to (XPP_FOCAL_LIST_PREVIEW_FACTS in the
 * target header, one entry per measured table, with the emulator evidence in
 * its comment) instead of guessing from the table's shape.
 *
 * A list with no fact keeps stock's behaviour outside a list: applied on OK
 * only. The two shapes the shared picker already previewed and cancelled
 * before the facts table existed (stock's artwork popups and the scales) keep
 * doing that. */
static unsigned int xpp_focal_list_preview_fact(const struct menu_table *table)
{
    static const unsigned short facts[][2] = { XPP_FOCAL_LIST_PREVIEW_FACTS {0u, 0u} };
    unsigned int i;
    if (!table || !table->id) return XPP_FOCAL_LIST_APPLY_ON_OK;
    for (i = 0; i < sizeof facts / sizeof facts[0] && facts[i][0]; ++i)
        if (facts[i][0] == table->id) return facts[i][1];
    return XPP_FOCAL_LIST_APPLY_ON_OK;
}

static unsigned int xpp_focal_list_preview_mode(const struct menu_table *table,
                                                unsigned int kind)
{
    const unsigned int fact = xpp_focal_list_preview_fact(table);
    if (fact) return fact;
    return kind == FM_XPP_CHILD_STOCK_VALUES || kind == FM_XPP_CHILD_AXIS ?
        XPP_FOCAL_LIST_PREVIEW_CANCEL : XPP_FOCAL_LIST_APPLY_ON_OK;
}

/* The page that previews the value its cursor highlights, or 0. */
static unsigned int xpp_focal_page_preview_table(const struct menu_table *table)
{
    if (!table || !table->property || table->property == XPP_FOCAL_SECTION_PROPERTY)
        return 0;
    return xpp_focal_list_preview_fact(table) ? table->property : 0;
}

/* A page opened: stock takes its settings snapshot again (bank 1), so the
 * value the list shows now becomes what BACK restores. A list that keeps the
 * highlighted value on BACK stages no snapshot at all. */
static void xpp_focal_page_preview_open(const struct menu_table *child)
{
    const unsigned int property = xpp_focal_page_preview_table(child);
    if (property) {
        xpp_focal_page_preview_property = property;
        xpp_focal_page_preview_cancel =
            xpp_focal_list_preview_fact(child) == XPP_FOCAL_LIST_PREVIEW_CANCEL;
        xpp_focal_page_preview_opening = FM_XppStock_settingKey(property);
        xpp_focal_page_preview_depth = xpp_focal_level_depth;
    } else if (xpp_focal_page_preview_property) {
        xpp_focal_page_preview_opening =
            FM_XppStock_settingKey(xpp_focal_page_preview_property);
    }
}

/* The cursor moved onto `raw` of the previewing page: apply its key as stock's
 * popup does, so the ISO value follows the highlight (AUTO rows included). */
static void xpp_focal_page_preview_row(unsigned int raw)
{
    const struct menu_table *table;
    if (!xpp_focal_page_preview_property ||
        xpp_focal_page_preview_depth != xpp_focal_level_depth)
        return;
    table = xpp_focal_level_table();
    if (!table || raw >= FM_XppStock_tableRows(table)) return;
    /* Each layout reports the focused row again: a value in use stays. */
    if (FM_XppStock_settingKey(xpp_focal_page_preview_property) ==
        (unsigned int)table->rows[raw].key) return;
    if (xpp_focal_commit_value(xpp_focal_page_preview_property,
                               (unsigned int)table->rows[raw].key, 1)) {
        FM_XppFocal_menuInvalidate();
        /* The list reads no row until it is laid out at the new revision, so
         * without a layout it would refuse the next key. */
#ifdef FM_XPP_NATIVE_FOCAL_MENU
        Focalized_MenuStack_changed();
#else
        FM_FocalHost_redraw();
#endif
    }
}

/* BACK cancels: stock restores the snapshot and leaves the list. A list that
 * keeps its highlighted value needs nothing here. */
static void xpp_focal_page_preview_close(void)
{
    if (!xpp_focal_page_preview_property ||
        xpp_focal_page_preview_depth != xpp_focal_level_depth)
        return;
    if (xpp_focal_page_preview_cancel)
        (void)xpp_focal_commit_value(xpp_focal_page_preview_property,
                                     xpp_focal_page_preview_opening, 0);
    xpp_focal_page_preview_property = 0;
    xpp_focal_page_preview_cancel = 0;
    FM_XppFocal_menuInvalidate();
}

static unsigned int xpp_focal_choice_property(const struct menu_table *parent,
                                         const struct menu_table *child, unsigned int raw)
{
    if (parent->id == XPP_FN_BUTTON_TABLE && child->id == XPP_FN_CHOOSER_TABLE)
        return XPP_FN_PROPERTY + raw;
#ifdef XPP_LARGE_INDICATOR_TABLE
    if (parent->id == XPP_LARGE_INDICATOR_TABLE && child->property == XPP_LARGE_INDICATOR_PROPERTY)
        return child->property + parent->rows[raw].key - XPP_LARGE_INDICATOR_FIRST_KEY;
#endif
    /* All three menu rows point to the same AUTO editor and value tables.
     * The opening row in the owned path identifies the slot being edited. */
    if (parent->id == XPP_FOCAL_EDITOR_ISO_AUTO_TABLE && xpp_focal_level_depth >= 2u &&
        parent == xpp_focal_level_table()) {
        const unsigned int level = xpp_focal_level_depth - 1u;
        const struct menu_table *iso = xpp_focal_levels[level - 1u].table;
        const unsigned int property =
            xpp_focal_iso_slot_property(iso->rows[xpp_focal_level_entry[level]].key, raw);
        if (property) return property;
    }
    return child->property;
}

/* OK on `visible`: open a value list (1), push a section (2), or handle the
 * row in Focal (4), or keep a previewed value and close its page (5). A zero
 * leaves the row to stock. */
unsigned int FM_XppFocal_menuSectionOpen(unsigned int tab, unsigned int visible,
                                           unsigned int top, unsigned int *current)
{
    const struct menu_table *table, *child, *page;
    struct xpp_focal_level *level;
    unsigned int raw, kind;
    if (!FM_XppFocal_menuOwnMode()) return 0;
    if (xpp_focal_level_depth) {
        table = xpp_focal_level_table();
        if (!table || visible >= xpp_focal_level_rows) return 0;
        raw = xpp_focal_level_map[visible];
        xpp_focal_levels[xpp_focal_level_depth - 1u].top = top;
    } else {
        table = FM_XppStock_tabTable(tab);
        raw = table ? FM_XppFocal_menuOwnRaw(tab, visible) : ~0u;
        if (!table || raw == ~0u) return 0;
        xpp_focal_level_tab_row = visible;
        xpp_focal_level_tab_top = top;
    }
    if (xpp_focal_level_depth ? xpp_focal_level_state[raw] == FM_XppMenu_DISABLED :
                           !FM_XppMenu_rowEnabled(tab, visible))
        return 0;
    /* In-place commands can run with stock's cursor parked on the tab.
     * Their callbacks consume the key without opening another screen. */
    const struct xpp_menu_item *item = xpp_menu_item_of_row_key(table->rows[raw].key);
    if (item && item->activate && (item->activate == fm_feature_display_toggle ||
                                  item->activate == FM_HideFilms_toggleRow ||
                                  item->activate == FM_InternalBackupMenu_activate)) {
        (void)item->activate(item, XPP_FOCAL_MENU_ACTIVATE_EVENT);
        FM_XppFocal_menuInvalidate();
        return 4;
    }
    if (FM_FocalEditorLive_isRow && FM_FocalEditorLive_isRow(table, (unsigned int)table->rows[raw].key)) {
        (void)FM_FocalEditorLive_open();
        return 4;
    }
    if (item && item == &bug_report_item && FM_ReportFocalRequest && FM_ReportFocalRequest())
        return 4;
    /* Any other lib/menu item row with its own .activate (TONE CURVE's screen): stock runs it, so
     * leave the row to stock instead of drawing the item's choices as a value list. The tone-curve
     * mod's row is Focal's own full screen (weak: a card without the mod keeps stock's). */
    if (xpp_menu_item_row_has_activate((unsigned int)table->rows[raw].key)) {
        if (Focalized_xt20ToneCurveOpen && Focalized_xt20ToneCurveOpen((unsigned int)table->rows[raw].key)) return 4;
        return 0;
    }
    child = (const struct menu_table *)table->rows[raw].child;
    if (table->id == XPP_FOCAL_MENU_DISPLAY_CUSTOM_TABLE) {
        unsigned int property = xpp_focal_display_checkbox(table, child);
        if (property && xpp_focal_apply_value(property, !xpp_menu_effective_key(property))) {
            FM_XppFocal_menuInvalidate();
            return 4;
        }
        return 0;
    }
    /* STANDARD has a stock action table, but its row sets MF ASSIST directly. */
    if (table->id == XPP_FOCAL_MF_ASSIST_TABLE && child &&
        child->id == XPP_FOCAL_MF_STANDARD_TABLE)
        return xpp_focal_apply_value(table->property, (unsigned int)table->rows[raw].key) ? 4u : 0u;
    if (xpp_menu_stock_row_has_opener(table, (unsigned int)table->rows[raw].key))
        return 0;
    /* An alias with a value publishes a caption table in its row. Use the
     * actual lib/menu page, built with the alias's context when it was enrolled. */
    page = item && (item->page || item->open_page) ? xpp_menu_item_page_table(item) : 0;
    if (page) child = page;
    if (!child) {
        /* A lib/menu value row on a page Focal owns (the controls dial
         * rows and their position rows): no stock table carries its
         * choices, so the row's own dynamic choices open as the list. */
        if (item && item->dynamic_choices && item->dynamic_choices->apply &&
            item->dynamic_choices->count &&
            FM_XppFocal_ownListOpenItem(item, current))
            return 1u;
        /* ISO and time-difference rows that set their page's own value. */
        if (xpp_focal_editor_section_value_row(table->id)) {
            const unsigned int key = (unsigned int)table->rows[raw].key;
            if (!xpp_focal_apply_value(table->property, key)) return 0;
            /* OK commits the row: stock's snapshot now holds it. */
            if (xpp_focal_page_preview_property == table->property &&
                xpp_focal_page_preview_depth == xpp_focal_level_depth) {
                xpp_focal_page_preview_opening = key;
                /* Stock's popup keeps the row and closes. */
                return 5;
            }
            return 4;
        }
        return 0;
    }
    enum xpp_menu_focal_table engine = xpp_menu_focal_table_kind(child);
    if (engine == XPP_MENU_FOCAL_CHOICES)
        return FM_XppFocal_ownListOpenTable(child, child->property, current) ? 1u : 0u;
    if (engine != XPP_MENU_FOCAL_PAGE && engine != XPP_MENU_FOCAL_OTHER) return 0;
    /* A stock text field's keyboard table (EDIT FILE NAME sRGB/Adobe RGB,
     * AUTHOR'S INFO, COPYRIGHT INFO): Focal's own keyboard edits the string
     * through stock's setter instead of stock's screen. */
#if XPP_FOCAL_HAS_TEXT_FIELDS
    if (engine == XPP_MENU_FOCAL_OTHER && FM_XppFocal_textField(child))
        return FM_XppFocal_textFieldOpen(child) ? 4u : 0u;
#endif
    /* SET UP's Fn button list: stock's eight buttons, each opening the
     * same chooser. Its rows carry no readable caption for every button, so
     * the kind is the body's own knowledge, and the shared Fn page draws it
     * with stock's camera body. */
    kind = (table->id == XPP_FN_BUTTON_TABLE || child->id == XPP_FN_BUTTON_TABLE) ?
        FM_XPP_CHILD_SECTION :
        FM_XppMenu_rowSection(table, raw) == child ? FM_XPP_CHILD_SECTION :
        FM_XppStock_childKind(child, child->id);
    if (kind == FM_XPP_CHILD_VALUES)
        {
            return FM_XppFocal_ownListOpenTable(child,
                xpp_focal_choice_property(table, child, raw), current) ? 1u : 0u;
        }
    /* Every scale is a range row the shared tree opens on its slider. */
    if (kind == FM_XPP_CHILD_AXIS) return 0;
    if (kind != FM_XPP_CHILD_SECTION || xpp_focal_level_depth >= XPP_FOCAL_LEVEL_MAX) return 0;
    level = &xpp_focal_levels[xpp_focal_level_depth];
    memset(level, 0, sizeof *level);
    level->table = child;
    if (item && item->open_page) level->opener = item;
    else if (page) xpp_menu_refresh_opened_page(item);
    level->tab = xpp_focal_level_depth ? xpp_focal_levels[0].tab : tab;
    level->key = child->id;
    level->kind = FM_XPP_CHILD_SECTION;
    xpp_focal_level_entry[xpp_focal_level_depth++] = raw;
    if (!xpp_focal_level_load()) {
        --xpp_focal_level_depth;
        xpp_menu_set_focal_page_opener(
            xpp_focal_level_depth ? xpp_focal_levels[xpp_focal_level_depth - 1u].opener : 0);
        return 0;
    }
    /* A page whose cursor sets its value opens on the value in use. */
    if (xpp_focal_page_preview_table(child)) {
        const unsigned int value = FM_XppStock_settingKey(child->property);
        for (unsigned int index = 0; index < xpp_focal_level_rows; ++index) {
            const unsigned int raw = xpp_focal_level_map[index];
            if ((unsigned int)child->rows[raw].key == value) {
                level->row = index;
                level->raw_row = raw;
                break;
            }
        }
    }
    xpp_focal_page_preview_open(child);
    return 2;
}

/* Restore the shared stack after a native screen gives up the display. */
unsigned int FM_XppFocal_menuSectionPath(FM_MenuId *path, FM_MenuId *focused)
{
    if (!xpp_focal_level_depth) return 0;
    path[0] = FM_XppMenu_rowId(xpp_focal_levels[0].tab, xpp_focal_level_tab_row);
    for (unsigned int i = 1; i < xpp_focal_level_depth; ++i)
        path[i] = FM_XppMenu_sectionRow(path[i - 1u], xpp_focal_level_entry[i]);
    *focused = FM_XppMenu_sectionRow(path[xpp_focal_level_depth - 1u],
                                     xpp_focal_levels[xpp_focal_level_depth - 1u].raw_row);
    return xpp_focal_level_depth;
}

int FM_XppFocal_menuSectionVisible(const struct menu_table *table, unsigned int raw)
{
    if (table != xpp_focal_level_table()) return -1;
    for (unsigned int i = 0; i < xpp_focal_level_rows; ++i)
        if (xpp_focal_level_map[i] == raw) return (int)i;
    return -1;
}

/* BACK inside a section: 1 when a level closed. */
int FM_XppFocal_menuSectionClose(void)
{
    if (!xpp_focal_level_depth) return 0;
    xpp_focal_page_preview_close();
    --xpp_focal_level_depth;
    if (xpp_focal_level_depth) (void)xpp_focal_level_load();
    else xpp_menu_set_focal_page_opener(0);
    return 1;
}

/* UP/DOWN inside a section, skipping the rows stock greys out; 1 when moved. */
int FM_XppFocal_menuSectionMove(int direction)
{
    struct xpp_focal_level *level;
    unsigned int next, checked;
    if (!xpp_focal_level_depth || !direction || !xpp_focal_level_rows) return 0;
    level = &xpp_focal_levels[xpp_focal_level_depth - 1u];
    next = direction < 0 ? (level->row + xpp_focal_level_rows - 1u) % xpp_focal_level_rows :
                           (level->row + 1u) % xpp_focal_level_rows;
    for (checked = 0; checked < xpp_focal_level_rows; ++checked) {
        if (xpp_focal_level_state[xpp_focal_level_map[next]] != FM_XppMenu_DISABLED) break;
        next = direction < 0 ? (next + xpp_focal_level_rows - 1u) % xpp_focal_level_rows :
                               (next + 1u) % xpp_focal_level_rows;
    }
    if (checked == xpp_focal_level_rows || next == level->row) return 0;
    level->row = next;
    level->raw_row = xpp_focal_level_map[next];
    xpp_focal_page_preview_row(level->raw_row);
    return 1;
}

int FM_XppFocal_menuSectionFocus(unsigned int visible)
{
    struct xpp_focal_level *level;
    if (!xpp_focal_level_depth || visible >= xpp_focal_level_rows) return 0;
    if (xpp_focal_level_state[xpp_focal_level_map[visible]] == FM_XppMenu_DISABLED) return 0;
    level = &xpp_focal_levels[xpp_focal_level_depth - 1u];
    level->row = visible;
    level->raw_row = xpp_focal_level_map[visible];
    xpp_focal_page_preview_row(level->raw_row);
    return 1;
}
/* Capture the user's selection before any native navigation runs. */
int FM_XppFocal_menuStockTarget(unsigned int tab, unsigned int visible,
                                   struct FM_XppFocalStockTarget *out)
{
    const struct menu_table *table = xpp_focal_level_depth ? xpp_focal_level_table() : FM_XppStock_tabTable(tab);
    unsigned int raw = xpp_focal_level_depth ?
        xpp_focal_levels[xpp_focal_level_depth - 1u].raw_row : FM_XppFocal_menuOwnRaw(tab, visible);
    if (!table || raw >= FM_XppStock_rawRows(table)) return 0;
    *out = (struct FM_XppFocalStockTarget){
        table, raw, table->rows[raw].key, table->rows[raw].child
    };
    return 1;
}

/* A changed native row must not open a different child on the way to the
 * target. A menu item can advertise a caption table and open its own page. */
static unsigned int xpp_focal_section_entry_row(const struct menu_table *table, unsigned int level)
{
    unsigned int raw = xpp_focal_level_entry[level];
    const struct menu_table *child = xpp_focal_levels[level].table;
    if (!table->rows || raw >= FM_XppStock_rawRows(table)) return ~0u;
    if (table->rows[raw].child == (unsigned int)child) return raw;
    const struct xpp_menu_item *item = xpp_menu_item_of_row_key(table->rows[raw].key);
    return item && (item->page || item->open_page) &&
        xpp_menu_item_page_table(item) == child ? raw : ~0u;
}

/* The raw row stock must open next to reach the focused row of the page Focal
 * shows: while stock is on one of the section's tables, the next level's row in
 * it, or the focused row itself; ~0u when stock is not on that path. `*last`
 * marks the row whose OK leaves Focal's page for stock's own screen. */
unsigned int FM_XppFocal_menuSectionNext(unsigned int tab, unsigned int visible,
                                           const void *table, unsigned int key, int *last)
{
    unsigned int i, row;
    if (last) *last = 0;
    if (xpp_focal_level_depth && xpp_focal_levels[0].tab != tab) return ~0u;
    if (key == FM_XppMenu_tabKey(tab) && FM_XppFocal_menu_is_tab(table, tab)) {
        if (!xpp_focal_level_depth) {
            row = FM_XppFocal_menuOwnRaw(tab, visible);
            if (row == ~0u) return ~0u;
            if (last) *last = 1;
            return row;
        }
        return xpp_focal_section_entry_row(table, 0);
    }
    for (i = 0; i < xpp_focal_level_depth; ++i) {
        if (xpp_focal_levels[i].table != table || xpp_focal_levels[i].key != key) continue;
        if (i + 1u < xpp_focal_level_depth) return xpp_focal_section_entry_row(table, i + 1u);
        if (last) *last = 1;
        return xpp_focal_levels[i].raw_row;
    }
    return ~0u;
}

int FM_XppFocal_myMenuList(const void *opaque_table)
{
#if XPP_FOCAL_HAS_MY_MENU
    const struct menu_table *table = opaque_table;
    if (!table) return 0;
    switch (table->id) {
    case XPP_FOCAL_MY_MENU_SETTINGS_TABLE:
    case XPP_FOCAL_MY_MENU_ADD_TABLE:
    case XPP_FOCAL_MY_MENU_SORT_TABLE:
    case XPP_FOCAL_MY_MENU_REMOVE_TABLE:
#define FM_XPP_MY_MENU_CASE(id) case id:
    XPP_FOCAL_MY_MENU_ADD_GROUPS(FM_XPP_MY_MENU_CASE)
#undef FM_XPP_MY_MENU_CASE
        return 1;
    default:
        return table->property == XPP_MY_MENU_POSITION_PROPERTY;
    }
#else
    (void)opaque_table;
    return 0;
#endif
}

/* Any MY MENU SETTING page Focal draws over stock's flow: the setting page,
 * the ADD ITEMS rail and its groups, the position step, RANK and REMOVE. */
int FM_XppFocal_myMenuPage(void)
{
    const struct menu_table *table = xpp_focal_child.table;
    return table && table == xpp_menu_current_table() && FM_XppFocal_myMenuList(table);
}

void FM_XppFocal_menuChildReset(void)
{
    memset(&xpp_focal_child, 0, sizeof xpp_focal_child);
    memset(&xpp_focal_covered, 0, sizeof xpp_focal_covered);
}

unsigned int FM_XppFocal_menuChildPrepare(const void *opaque_table,
                                           unsigned int key)
{
    const struct menu_table *table = opaque_table;
    unsigned int raw_rows, title_resource, kind;
    char title[FOCAL_TEXT_BYTES];
    enum xpp_menu_focal_table engine = xpp_menu_focal_table_kind(table);
    if (!table || xpp_menu_current_table() != table || table->id != key ||
        engine == XPP_MENU_FOCAL_CAPTION || engine == XPP_MENU_FOCAL_NATIVE_SCREEN) {
        FM_XppFocal_menuChildReset();
        return FM_XPP_CHILD_NONE;
    }
    if (FM_XppFocal_myMenuList(table) || engine == XPP_MENU_FOCAL_PAGE ||
        engine == XPP_MENU_FOCAL_DYNAMIC_PAGE)
        kind = FM_XPP_CHILD_SECTION;
    else if (engine == XPP_MENU_FOCAL_CHOICES)
        kind = FM_XPP_CHILD_VALUES;
    else
        kind = FM_XppStock_childKind(table, key);
    const struct menu_table *preview = 0;
    const struct menu_table *stock_table = table;
#if XPP_FOCAL_HAS_MY_MENU
    if (table->id == XPP_FOCAL_MY_MENU_ADD_TABLE)
        preview = xpp_menu_my_menu_add_preview(xpp_menu_current_visible_cursor());
    stock_table = xpp_menu_my_menu_stock_table(table);
#endif
    if (preview && preview != xpp_focal_child.preview) FM_XppFocal_menuInvalidate();
    raw_rows = FM_XppStock_tableRows(preview ? preview : table);
    title_resource = kind == FM_XPP_CHILD_SECTION && raw_rows &&
        engine != XPP_MENU_FOCAL_OTHER ? table->resources[0].words[XPP_FOCAL_MENU_TITLE_WORD] :
        FM_XppStock_childTitle(stock_table);
    if (kind == FM_XPP_CHILD_SECTION) {
        unsigned int fn_title = Focalized_xt20NativeFnSectionTitle(table);
        if (fn_title) title_resource = fn_title;
    }
    if (FM_XppFocal_myMenuList(table) && !title_resource && raw_rows)
        title_resource = table->resources[0].words[XPP_FOCAL_MENU_TITLE_WORD];
    /* A mod page's title is the engine's own text: a label word (0xfe | index) or
     * an XPP_MENU_TEXT declaration. The stock caption readers cannot resolve
     * either, so every lib/menu page used to fail preparation here and stock
     * drew the page with its own list. */
    const char *engine_title = kind == FM_XPP_CHILD_SECTION && raw_rows &&
        engine != XPP_MENU_FOCAL_OTHER && title_resource ?
        xpp_menu_word_text(title_resource) : 0;
    int titled = 0;
    if (engine_title && engine_title[0]) {
        unsigned int length = 0;
        while (engine_title[length] && length + 1u < sizeof title) {
            title[length] = engine_title[length];
            ++length;
        }
        title[length] = 0;
        titled = length != 0;
    } else if (title_resource) {
        titled = FM_XppStock_rowText(title_resource, title);
    }
    if (kind == FM_XPP_CHILD_NONE || !raw_rows || !titled) {
        FM_XppFocal_menuChildReset();
        return FM_XPP_CHILD_NONE;
    }
    if (table != xpp_focal_child.table) {
        if (kind != FM_XPP_CHILD_SECTION && xpp_focal_child.kind == FM_XPP_CHILD_SECTION &&
            !xpp_focal_child.preview && (const struct menu_table *)table->parent == xpp_focal_child.table)
            xpp_focal_covered = xpp_focal_child;
        else
            memset(&xpp_focal_covered, 0, sizeof xpp_focal_covered);
    }
    xpp_focal_child.table = table;
    xpp_focal_child.preview = preview;
    xpp_focal_child.key = key;
    xpp_focal_child.stock_values = kind == FM_XPP_CHILD_STOCK_VALUES;
    xpp_focal_child.kind = xpp_focal_child.stock_values ? FM_XPP_CHILD_VALUES : kind;
    xpp_focal_child.raw_rows = raw_rows;
    Focal_textSet(&xpp_focal_child.title, title);
    return xpp_focal_child.kind;
}

unsigned int FM_XppFocal_menuChildRawRows(void) { return xpp_focal_child.raw_rows; }

int FM_XppFocal_menuEngineChild(const void *table)
{
    enum xpp_menu_focal_table kind = xpp_menu_focal_table_kind(table);
    return kind == XPP_MENU_FOCAL_PAGE || kind == XPP_MENU_FOCAL_DYNAMIC_PAGE ||
        kind == XPP_MENU_FOCAL_CHOICES;
}

/* The key of the page under the value list stock has open, 0 when none. */
unsigned int FM_XppFocal_menuCoveredKey(void)
{
    return xpp_focal_child.table && xpp_menu_current_table() == xpp_focal_child.table ?
        xpp_focal_covered.key : 0u;
}

unsigned int FM_XppFocal_menuChildVisibleRows(void)
{
    return xpp_focal_child.table && xpp_menu_current_table() == xpp_focal_child.table ?
        (xpp_focal_child.preview ? xpp_focal_child.raw_rows : xpp_menu_current_visible_row_count()) : 0;
}

unsigned int FM_XppFocal_menuChildVisibleCursor(void)
{
    return xpp_focal_child.table && xpp_menu_current_table() == xpp_focal_child.table ?
        (xpp_focal_child.preview ? 0u : xpp_menu_current_visible_cursor()) : ~0u;
}

/* Compare against the model currently supplying Focal's rows. A table that
 * failed child preparation or belongs to a native handoff is left to stock. */
int FM_XppFocal_menuMirrorsTable(const void *table, unsigned int key,
                                  unsigned int raw_row)
{
    if (!table) return 0;
    if (xpp_focal_level_table() == table) return ((const struct menu_table *)table)->id == key;
    return xpp_focal_child.kind && xpp_focal_child.table == table && xpp_focal_child.key == key &&
        (xpp_focal_child.preview ||
         (raw_row < xpp_focal_child.raw_rows && xpp_menu_current_row_visible(raw_row)));
}

/* The title of the page Focal mirrors; a value list leaves its page's title. */
int FM_XppFocal_menuPageTitle(char *out, unsigned int capacity)
{
    const struct Focal_Text *title = FM_XppFocal_menuCoveredKey() ?
        &xpp_focal_covered.title : &xpp_focal_child.title;
    unsigned int length = 0;
    if (!out || !capacity || !title->utf8[0]) return 0;
    while (length + 1u < sizeof title->utf8 && title->utf8[length]) ++length;
    if (length + 1u > capacity) return 0;
    memcpy(out, title->utf8, length + 1u);
    return 1;
}

/* ---- Value lists Focal runs itself (X70 model) ---------------------------
 *
 * OK on a REC tab row whose child is a plain value list opens that list over
 * the page without stock: stock stays parked on its tab. Rows come from the
 * child table, hidden and greyed through menucom_request as stock's node
 * does; a choice goes through stock's own setter and the commit steps its
 * dispatcher runs (xpp_focal_apply_value), so no stock menu cursor or menu state
 * machine has to be positioned for it. */

unsigned int FM_XppFocal_captionGlyph(const char *text)
{
    return FM_XppStock_captionGlyph(text);
}

/* Whether a caption that starts with a pictogram goes on with text and then
 * another pictogram (a dial and its letter, twice). A film's icon has the
 * film's wordmark right after it, which is no text. */
static int later_pictogram(const char *caption)
{
    if (FM_XppFocal_captionGlyph(caption + 3)) return 0;
    for (const char *at = caption + 3; *at; ++at)
        if (FM_XppFocal_captionGlyph(at)) return 1;
    return 0;
}

/* The icon a mod's choice declares (lib/menu-stock-choices, where the build has it). */
extern unsigned int xpp_menu_stock_row_icon(unsigned int setting, unsigned int key) __attribute__((weak));

/* A list row's leading icon, as X70's own lists show one: the stock caption's
 * pictogram, which moves out of the label into the icon column, or the icon a
 * mod caption declares (XPP_MENU_ICON_TEXT) or the table's own icon word holds
 * (lib/menu: the Fn chooser's word 1, the Q lists' word 4). A row that declares
 * none keeps none. */
void FM_XppFocal_rowLeadingIcon(const struct menu_table *table,
                                  const struct menu_resource *record,
                                  unsigned int key, struct Focal_Row *row)
{
    unsigned int code, icon;
    if (!row) return;
    if ((code = FM_XppFocal_captionGlyph(row->label.utf8)) != 0) {
        char *text = row->label.utf8;
        memmove(text, text + 3, strlen(text + 3) + 1u);
        row->icon_glyph = code;
        return;
    }
    icon = xpp_menu_row_icon(table, record);
    if (!icon) icon = xpp_menu_row_key_icon(table, key);
    if (!icon && table && xpp_menu_stock_row_icon)
        icon = xpp_menu_stock_row_icon(table->property, key);
    if (icon) {
        FM_XppFocal_recordRowIcon(icon);
        row->icon_vector = icon;
    }
}

static struct {
    const struct menu_table *table;
    const struct xpp_menu_item *item; /* item-backed list: the row's dynamic choices */
    unsigned int property; /* the slot property when it differs from the table's */
    unsigned int count;
    unsigned int opening;  /* the value the list opened on (a stock-previewed list) */
    unsigned char pixel;   /* the aspect mod's size-only IMAGE SIZE table */
    unsigned char preview; /* stock applies the highlighted choice while the cursor moves */
    unsigned char cancel;  /* stock puts the opening value back on BACK */
    unsigned char previewed; /* a preview staged a value other than the opening one */
    unsigned char stock_values; /* the rows draw as the stock popup's artwork rows */
    unsigned char picked;  /* the X-T20 model publishes this list as stock's popup */
    unsigned char range;   /* the rows are a scale's steps: a range, on the shared slider */
    unsigned short raw[XPP_FOCAL_OPTION_MAX_ROWS];
    unsigned char state[XPP_FOCAL_OPTION_MAX_ROWS];
} xpp_focal_own_list;

/* What tests read about the open value list: its rows' keys and the icon the
 * picker draws for each (IMAGE QUALITY's icons). */
struct FM_XppFocalOwnListProbe {
    unsigned int ready, count, refused, preview;
    unsigned int keys[64];
    unsigned int icons[64];
};
struct FM_XppFocalOwnListProbe FM_XppFocal_ownListProbe;

void FM_XppFocal_ownListClose(void) { memset(&xpp_focal_own_list, 0, sizeof xpp_focal_own_list); }
unsigned int FM_XppFocal_ownListCount(void) { return xpp_focal_own_list.count; }
unsigned int FM_XppFocal_ownListId(void)
{
    if (xpp_focal_own_list.item)
        return (unsigned int)(size_t)xpp_focal_own_list.item;
    return xpp_focal_own_list.table ? xpp_focal_own_list.table->id : 0u;
}

/* Opens a lib/menu value row's dynamic choices as Focal's own list. The
 * item's own count/current/allowed describe the rows, its apply (and
 * commit, when it has one) stores the choice, as in lib/menu's popup. */
int FM_XppFocal_ownListOpenItem(const struct xpp_menu_item *item, unsigned int *current)
{
    const struct xpp_menu_choices *choices;
    unsigned int count, i, selectable = 0;
    int cur;
    FM_XppFocal_ownListClose();
    if (!item || !(choices = item->dynamic_choices) || !choices->count || !choices->apply ||
        !FM_XppFocal_menuOwnMode())
        return 0;
    count = choices->count(item);
    if (!count || count > XPP_FOCAL_OPTION_MAX_ROWS) {
        FM_XppFocal_ownListProbe.refused = 20u;
        return 0;
    }
    cur = choices->current ? choices->current(item) : -1;
    for (i = 0; i < count; ++i) {
        const int allowed = !choices->allowed || choices->allowed(item, i);
        xpp_focal_own_list.state[i] = allowed ? 0 : FM_XppMenu_DISABLED;
        xpp_focal_own_list.raw[i] = (unsigned short)i;
        selectable += allowed != 0;
    }
    if (!selectable) {
        FM_XppFocal_ownListProbe.refused = 21u;
        FM_XppFocal_ownListClose();
        return 0;
    }
    xpp_focal_own_list.item = item;
    xpp_focal_own_list.count = count;
    xpp_focal_own_list.opening = cur < 0 || (unsigned int)cur >= count ? 0u : (unsigned int)cur;
    if (current) *current = xpp_focal_own_list.opening;
    FM_XppFocal_ownListProbe.count = count < 64u ? count : 64u;
    for (i = 0; i < FM_XppFocal_ownListProbe.count; ++i)
        FM_XppFocal_ownListProbe.keys[i] = i;
    FM_XppFocal_ownListProbe.ready = 1;
    if (current && count && xpp_focal_own_list.state[*current] == FM_XppMenu_DISABLED)
        *current = FM_XppFocal_ownListStep(*current, 1);
    return 1;
}

/* Opens `child` as Focal's own list; 1 with *current set to the row of the
 * current value, 0 when `child` is not a list Focal runs (stock keeps it). */
int FM_XppFocal_ownListOpenTable(const struct menu_table *child, unsigned int property,
                                  unsigned int *current)
{
    unsigned int kind, count, r, value, selectable = 0;
    int engine = xpp_menu_focal_table_kind(child) == XPP_MENU_FOCAL_CHOICES;
    FM_XppFocal_ownListClose();
    if (!property) property = child ? child->property : 0;
    if (!FM_XppFocal_menuOwnMode() || !child || !property ||
        property == XPP_FOCAL_SECTION_PROPERTY) {
        FM_XppFocal_ownListProbe.refused = 1;
        return 0;
    }
    if (engine && !xpp_menu_focal_prepare_choices(child)) return 0;
    count = FM_XppStock_tableRows(child);
    if (!count || count > XPP_FOCAL_OPTION_MAX_ROWS) {
        FM_XppFocal_ownListProbe.refused = 2;
        return 0;
    }
    /* lib/menu's page, item and action nodes: one key-0 row that opens nothing
     * Focal can list. Stock runs them (its own page, or a confirmation). */
    if (!engine && count == 1u && (unsigned int)child->rows[0].key == 0u &&
        (child->index == XPP_MENU_SETUP_POPUP || child->property == child->id))
        return 0;
    kind = engine ? FM_XPP_CHILD_VALUES : FM_XppStock_childKind(child, child->id);
    if (kind != FM_XPP_CHILD_VALUES && kind != FM_XPP_CHILD_AXIS &&
        kind != FM_XPP_CHILD_STOCK_VALUES) {
        FM_XppFocal_ownListProbe.refused = 3 + kind;
        return 0;
    }
    value = FM_XppStock_settingKey(property);
    *current = 0;
    /* The shared AUTO and large indicator child properties retain stock's option rules. */
    const struct menu_table *parent = (const struct menu_table *)child->parent;
    unsigned int request;
    unsigned char slot;
    const unsigned int availability = (parent && parent->id == XPP_FOCAL_EDITOR_ISO_AUTO_TABLE) ||
        FM_XppStock_sharedSlot(property, &request, &slot) ? child->property : property;
    for (r = 0; r < count; ++r) {
        unsigned int key = (unsigned int)child->rows[r].key;
        unsigned int state = menucom_request(availability, key) & 0xffu;
        if (state == FM_XppMenu_HIDDEN) continue;
        if (engine && !xpp_menu_focal_choice_allowed(child, key)) state = FM_XppMenu_DISABLED;
        if (key == value) *current = xpp_focal_own_list.count;
        xpp_focal_own_list.state[xpp_focal_own_list.count] = (unsigned char)state;
        xpp_focal_own_list.raw[xpp_focal_own_list.count++] = (unsigned short)r;
        selectable += state != FM_XppMenu_DISABLED;
    }
    if (!xpp_focal_own_list.count || (!engine && !selectable)) {
        FM_XppFocal_ownListProbe.refused = xpp_focal_own_list.count ? 9u : 10u;
        FM_XppFocal_ownListClose();
        return 0;
    }
    xpp_focal_own_list.table = child;
    xpp_focal_own_list.property = property;
    xpp_focal_own_list.pixel = (unsigned char)xpp_focal_pixel_size_table(child);
    /* The class stock's own screen for this list has (the body's facts): a
     * preview stages every move, and BACK restores or keeps what the facts
     * say. A list stock applies only on OK stays that way. */
    const unsigned int preview = xpp_focal_list_preview_mode(child, kind);
    xpp_focal_own_list.stock_values = (unsigned char)(kind == FM_XPP_CHILD_STOCK_VALUES);
    xpp_focal_own_list.range = (unsigned char)(kind == FM_XPP_CHILD_AXIS);
    xpp_focal_own_list.preview = (unsigned char)(preview != XPP_FOCAL_LIST_APPLY_ON_OK);
    xpp_focal_own_list.cancel = (unsigned char)(preview == XPP_FOCAL_LIST_PREVIEW_CANCEL);
    /* The artwork popups and the scales were the lists the X-T20 model
     * published as stock's popup before the facts table; keep that. */
    xpp_focal_own_list.picked =
        (unsigned char)(kind == FM_XPP_CHILD_STOCK_VALUES || kind == FM_XPP_CHILD_AXIS);
    xpp_focal_own_list.opening = value;
    FM_XppFocal_ownListProbe.preview = kind;
    /* What the list shows, as tools read it: each row's key and the icon the
     * picker draws (IMAGE QUALITY's stock and mod quality icons). */
    FM_XppFocal_ownListProbe.count =
        xpp_focal_own_list.count < 64u ? xpp_focal_own_list.count : 64u;
    for (r = 0; r < FM_XppFocal_ownListProbe.count; ++r) {
        unsigned int key = (unsigned int)child->rows[xpp_focal_own_list.raw[r]].key;
        FM_XppFocal_ownListProbe.keys[r] = key;
        FM_XppFocal_ownListProbe.icons[r] =
            child->property == XPP_FOCAL_Q_PROP_QUALITY ? xpp_focal_quality_icon(key) : 0;
    }
    FM_XppFocal_ownListProbe.ready = 1;
    if (selectable && xpp_focal_own_list.state[*current] == FM_XppMenu_DISABLED)
        *current = FM_XppFocal_ownListStep(*current, 1);
    return 1;
}

/* The shared picker opens this body's list: publish the list and the row it
 * opens on to the X-T20 model, which keeps describing the value list open
 * over the page even though the shared view draws it. */
static int xpp_focal_choice_open(const struct menu_table *table, unsigned int property,
                           unsigned int *current)
{
    if (!FM_XppFocal_ownListOpenTable(table, property, current)) return 0;
    if (xpp_focal_own_list.picked)
        FM_XppFocal_menuPickedOption(FM_XppFocal_ownListId(),
                                      FM_XppFocal_ownListCount(),
                                      current ? *current : 0u);
    return 1;
}

/* A scale whose steps Focal shows on the shared slider. */
static int xpp_focal_choice_range(const struct menu_table *table, unsigned int raw)
{
    const struct menu_table *child;
    if (!table || raw >= FM_XppStock_tableRows(table)) return 0;
    child = (const struct menu_table *)table->rows[raw].child;
    return child && FM_XppStock_childKind(child, child->id) == FM_XPP_CHILD_AXIS;
}

/* The list open now is a scale (the shared slider owns it). */
static int xpp_focal_choice_is_range(void)
{
    return xpp_focal_own_list.range != 0;
}

/* lib/menu keeps the cursor on the page while Focal presents its chooser. */
int FM_XppFocal_menuPageChoice(unsigned int visible, unsigned int *current)
{
    const struct menu_table *table = xpp_focal_child.table;
    enum xpp_menu_focal_table kind = xpp_menu_focal_table_kind(table);
    if ((kind != XPP_MENU_FOCAL_PAGE && kind != XPP_MENU_FOCAL_DYNAMIC_PAGE) ||
        xpp_menu_current_table() != table) return 0;
    unsigned int raw = xpp_menu_current_visible_row(visible);
    if (raw >= xpp_focal_child.raw_rows || !xpp_menu_current_row_selectable(raw)) return 0;
    const struct menu_table *child = (const struct menu_table *)table->rows[raw].child;
    return xpp_menu_focal_table_kind(child) == XPP_MENU_FOCAL_CHOICES &&
        FM_XppFocal_ownListOpenTable(child, child->property, current);
}

static int xpp_focal_own_list_row(unsigned int visible, struct Focal_Row *out)
{
    char text[FOCAL_TEXT_BYTES];
    const struct menu_table *table = xpp_focal_own_list.table;
    if ((!table && !xpp_focal_own_list.item) || visible >= xpp_focal_own_list.count) return 0;
    memset(out, 0, sizeof *out);
    if (xpp_focal_own_list.item) {
        const struct xpp_menu_choices *choices = xpp_focal_own_list.item->dynamic_choices;
        const char *label = choices && choices->label ?
            choices->label(xpp_focal_own_list.item, visible) : 0;
        Focal_textSet(&out->label, label ? label : "");
        out->disabled = xpp_focal_own_list.state[visible] == FM_XppMenu_DISABLED;
        return 1;
    }
    if (xpp_focal_own_list.pixel) {
        /* ASPECT RATIO has its own row, so this picker names the size class. */
        unsigned int key = (unsigned int)table->rows[xpp_focal_own_list.raw[visible]].key;
        unsigned int size = key - XPP_IMAGE_SIZE_FIRST_PROJECTION_KEY, icon = xpp_focal_pixel_size_icon(size);
        struct xpp_focal_shape_ratio ratio = {0, 0};
        struct FM_XppFocalPixelSizeProbe *probe = &FM_XppFocal_pixelSizeProbe;
        if (!icon) return 0;
        out->icon_vector = icon;
        const char label[] = {"LMS"[size], '\0'};
        Focal_textSet(&out->label, label);
        if (size < XPP_IMAGE_SIZE_STOCK_SIZES) {
            if (shape_aspect_ratio_current) ratio = shape_aspect_ratio_current();
            probe->icons[size] = icon;
            memcpy(probe->labels[size], label, sizeof label);
            probe->ratio_width = ratio.width;
            probe->ratio_height = ratio.height;
            probe->count = XPP_IMAGE_SIZE_STOCK_SIZES;
            probe->ready = 1;
        }
        out->disabled = xpp_focal_own_list.state[visible] == FM_XppMenu_DISABLED;
        return 1;
    }
    unsigned int raw = xpp_focal_own_list.raw[visible];
    const struct menu_resource *record = &table->resources[raw];
    const unsigned int key = table->rows[raw].key;
    if (xpp_focal_own_list.stock_values) {
        /* Stock's popup for such a list draws each choice's own artwork: the
         * strip icon, or the pictogram word 1 holds. The caption word is the
         * page's, not the choice's, so no row carries a label. */
        const unsigned int icon = FM_XppStock_choiceArtwork(record);
        if (icon) {
            FM_XppFocal_recordRowIcon(icon);
            out->icon_vector = icon;
        } else if (FM_XppStock_choiceLabel(table, raw, text)) {
            Focal_textSet(&out->label, text);
            FM_XppFocal_rowLeadingIcon(table, record, key, out);
        }
        out->disabled = xpp_focal_own_list.state[visible] == FM_XppMenu_DISABLED;
        return icon || out->label.utf8[0];
    }
    if (table->property == XPP_SETP_PIXEL) {
        /* The I.Q. table's pictogram contains both the size and aspect.
         * Its separate popup caption names only the aspect. */
        const unsigned int icon = FM_XppStock_choiceArtwork(record);
        if (icon) {
            FM_XppFocal_recordRowIcon(icon);
            out->icon_vector = icon;
            out->disabled = xpp_focal_own_list.state[visible] == FM_XppMenu_DISABLED;
            return 1;
        }
    }
    const char *caption = FM_XppStock_choiceLabel(table, raw, text);
    if (!caption) return 0;
    Focal_textSet(&out->label, caption);
    /* A film's stock wordmark and its suffix form a single name, and so do
     * the dials and functions of a COMMAND DIAL SETTING choice. */
    if (!FM_XppFocal_captionGlyph(caption) ||
        (caption[3] != '/' && caption[3] != '+' && !later_pictogram(caption)))
        FM_XppFocal_rowLeadingIcon(table, record, key, out);
    /* The Fn chooser lists each function with stock's own icon, which the
     * record keeps in its caption word beside the name. */
    if (table->id == XPP_FN_CHOOSER_TABLE) {
        unsigned int icon = FM_XppStock_valueResource(table, key,
                                                      XPP_FOCAL_MENU_CAPTION_WORD);
        if (icon) {
            FM_XppFocal_recordRowIcon(icon);
            out->icon_vector = icon;
        }
    }
    /* IMAGE QUALITY's rows carry the icons its Fn chooser shows; the text
     * captions stay beside them. */
    if (table->property == XPP_FOCAL_Q_PROP_QUALITY) {
        unsigned int icon = xpp_focal_quality_icon(key);
        if (icon) out->icon_vector = icon;
    }
    out->disabled = xpp_focal_own_list.state[visible] == FM_XppMenu_DISABLED;
    return 1;
}

/* The next selectable row from `row` in direction `step`, wrapping as stock's
 * popups do; `row` itself when none other is. */
unsigned int FM_XppFocal_ownListStep(unsigned int row, int step)
{
    unsigned int i, count = xpp_focal_own_list.count, next = row;
    for (i = 0; i < count; ++i) {
        next = (next + count + (step < 0 ? count - 1u : 1u)) % count;
        if (xpp_focal_own_list.state[next] != FM_XppMenu_DISABLED) return next;
    }
    return row;
}

/* Match MenuPicker: a LEFT exit keeps a changed, allowed value, not an
 * assignment, an opener, a live scale or a list without a held choice.
 * Item-backed lists here include the native control assignment catalogs. */
int FM_XppFocal_ownListKeepOnExit(unsigned int row)
{
    const struct menu_table *table = xpp_focal_own_list.table;
    const unsigned int property = xpp_focal_own_list.property;
    unsigned int raw, key, i;
    if (!table || xpp_focal_own_list.item || xpp_focal_own_list.range ||
        !property || row >= xpp_focal_own_list.count ||
        xpp_focal_own_list.state[row] == FM_XppMenu_DISABLED ||
        table->id == XPP_FN_CHOOSER_TABLE ||
        property - XPP_FN_PROPERTY < XPP_FN_PROPERTIES ||
        property - XPP_Q_PROPERTY < XPP_Q_PROPERTIES)
        return 0;
    raw = xpp_focal_own_list.raw[row];
    key = (unsigned int)table->rows[raw].key;
    if (table->rows[raw].child) return 0;
    const int engine = xpp_menu_focal_table_kind(table) == XPP_MENU_FOCAL_CHOICES;
    const bool allowed = !engine || xpp_menu_focal_choice_allowed(table, key);
    const bool confirmation = engine && xpp_menu_focal_choice_requires_confirmation(table);
    for (i = 0; i < xpp_focal_own_list.count; ++i)
        if ((unsigned int)table->rows[xpp_focal_own_list.raw[i]].key == xpp_focal_own_list.opening)
            return FM_Action_keepChoiceOnExit(xpp_focal_own_list.opening, key,
                                               allowed, confirmation, false);
    return 0;
}

/* Show or play a value of the open list that stock's setter only stores in
 * the SET-UP modes: a display adjustment goes to the display its setting
 * names, whichever one shows the menu, and a highlighted shutter sound plays.
 * `highlighted` is 0 for the value a list leaves behind, which for EVF
 * BRIGHTNESS on AUTO is not the manual level. */
static void xpp_focal_list_present(unsigned int property, unsigned int key, int highlighted)
{
#ifdef XPP_DISPLAY_OUTPUT_LCD
    extern unsigned int setp_get(unsigned int property, unsigned int slot)
        __attribute__((long_call));
    extern int ui_request_display_brightness(unsigned int output, unsigned int level)
        __attribute__((long_call));
    extern int ui_request_display_color(unsigned int output, unsigned int level)
        __attribute__((long_call));
    /* The requests take the stored level, not the list's row key. */
    switch (property) {
    case XPP_FOCAL_PROP_LCD_BRIGHTNESS:
        (void)ui_request_display_brightness(XPP_DISPLAY_OUTPUT_LCD, setp_get(property, 0) & 0xffu);
        break;
    case XPP_FOCAL_PROP_EVF_BRIGHTNESS:
        (void)ui_request_display_brightness(XPP_DISPLAY_OUTPUT_EVF,
            highlighted || setp_get(XPP_FOCAL_PROP_EVF_BRIGHTNESS_MODE, 0) ?
                setp_get(property, 0) & 0xffu : XPP_DISPLAY_BRIGHTNESS_AUTO);
        break;
    case XPP_FOCAL_PROP_LCD_COLOR:
        (void)ui_request_display_color(XPP_DISPLAY_OUTPUT_LCD, setp_get(property, 0) & 0xffu);
        break;
    case XPP_FOCAL_PROP_EVF_COLOR:
        (void)ui_request_display_color(XPP_DISPLAY_OUTPUT_EVF, setp_get(property, 0) & 0xffu);
        break;
    case XPP_FOCAL_PROP_SHUTTER_SOUND:
        if (highlighted) FM_FocalHost_actionSound(XPP_BEEP_SHUTTER_SOUND_1 + key);
        break;
    default:
        break;
    }
#else
    (void)property;
    (void)key;
    (void)highlighted;
#endif
}

/* Applies row `row`. The view owns when the list closes. */
int FM_XppFocal_ownListApply(unsigned int row)
{
    const struct menu_table *table = xpp_focal_own_list.table;
    unsigned int key, property = xpp_focal_own_list.property;
    if (xpp_focal_own_list.item) {
        const struct xpp_menu_choices *choices = xpp_focal_own_list.item->dynamic_choices;
        if (!choices || !choices->apply || row >= xpp_focal_own_list.count ||
            xpp_focal_own_list.state[row] == FM_XppMenu_DISABLED || !FM_XppFocal_menuOwnMode())
            return 0;
        choices->apply(xpp_focal_own_list.item, row);
        if (choices->commit) choices->commit(xpp_focal_own_list.item, row);
        xpp_focal_own_list.opening = row;
        FM_XppFocal_menuInvalidate();
        return 1;
    }
    if (!table || row >= xpp_focal_own_list.count ||
        xpp_focal_own_list.state[row] == FM_XppMenu_DISABLED || !FM_XppFocal_menuOwnMode())
        return 0;
    key = (unsigned int)table->rows[xpp_focal_own_list.raw[row]].key;
    if (!xpp_focal_apply_value(property, key)) return 0;
#ifdef XPP_FOCAL_PROP_EVF_BRIGHTNESS_MODE
    /* Stock's MANUAL row leaves AUTO before its scale opens; here the accepted
     * level does, so BACK keeps AUTO. */
    if (property == XPP_FOCAL_PROP_EVF_BRIGHTNESS)
        (void)xpp_focal_apply_value(XPP_FOCAL_PROP_EVF_BRIGHTNESS_MODE, 1u);
#endif
    xpp_focal_list_present(property, key, 0);
    if (xpp_focal_own_list.range) ++FM_XppFocal_axisProbe.applies;
    if (xpp_menu_focal_table_kind(table) == XPP_MENU_FOCAL_CHOICES)
        xpp_menu_focal_commit_choice(table, key);
    xpp_focal_own_list.opening = key;
    xpp_focal_own_list.previewed = 0;
    FM_XppFocal_menuPickedOptionClosed();
    return 1;
}

/* The row of the list whose key is `key`, or ~0u. */
static unsigned int xpp_focal_own_list_row_of_key(unsigned int key)
{
    const struct menu_table *table = xpp_focal_own_list.table;
    if (!table) return ~0u;
    for (unsigned int row = 0; row < xpp_focal_own_list.count; ++row)
        if ((unsigned int)table->rows[xpp_focal_own_list.raw[row]].key == key) return row;
    return ~0u;
}

/* Stock's staged preview for a list it previews: show `key`, or end the
 * staging for FM_ACTION_NONE. The same setter stock's own screen walks, run
 * ahead of its OK: a list that cancels puts the value it opened with back on
 * BACK, one that keeps leaves the highlighted value. */
int FM_XppFocal_ownListPreview(unsigned int key)
{
    unsigned int property = xpp_focal_own_list.property;
    if (!xpp_focal_own_list.table || !xpp_focal_own_list.preview || !property ||
        !FM_XppFocal_menuOwnMode())
        return 0;
    if (key == FM_ACTION_NONE) {
        if (xpp_focal_own_list.previewed && xpp_focal_own_list.cancel) {
            (void)xpp_focal_commit_value(property, xpp_focal_own_list.opening, 1);
            xpp_focal_list_present(property, xpp_focal_own_list.opening, 0);
        }
        xpp_focal_own_list.previewed = 0;
        if (xpp_focal_own_list.stock_values) FM_XppFocal_menuPickedOptionClosed();
        FM_XppFocal_menuInvalidate();
        return 1;
    }
    if (!xpp_focal_commit_value(property, key, 1)) return 0;
    xpp_focal_list_present(property, key, 1);
    xpp_focal_own_list.previewed = (unsigned char)(key != xpp_focal_own_list.opening);
    if (xpp_focal_own_list.stock_values) {
        const unsigned int row = xpp_focal_own_list_row_of_key(key);
        if (row != ~0u)
            FM_XppFocal_menuPickedOption(FM_XppFocal_ownListId(),
                                          FM_XppFocal_ownListCount(), row);
    }
    FM_XppFocal_menuInvalidate();
    return 1;
}

/* ---- Scale screens on the shared slider (X70 live slider) ----------------
 *
 * A leaf value table whose header names one row per page (LCD BRIGHTNESS,
 * PLAYBACK VOLUME, MIC LEVEL, the WB tunings, vignetting) is a scale. Focal
 * opens it as the value list it already runs (its rows, hidden/disabled states
 * and stock-equivalent apply) and the shared MenuSlider page shows one value at
 * a time: every move stages the level through stock's setter, BACK restores the
 * opening level and OK commits the shown one. The body's own slider page
 * (live_slider.c) names the row's title and artwork. */
volatile struct FM_XppFocalAxisProbe FM_XppFocal_axisProbe;

/* A display adjustment: stepping it previews the panel the camera shows. */
static int xpp_focal_display_setting(unsigned int property)
{
    switch (property) {
    case XPP_FOCAL_PROP_LCD_BRIGHTNESS:
    case XPP_FOCAL_PROP_EVF_BRIGHTNESS:
    case XPP_FOCAL_PROP_LCD_COLOR:
    case XPP_FOCAL_PROP_EVF_COLOR:
        return 1;
    default:
        return 0;
    }
}

/* The open scale is a display adjustment: its page shows the live image behind
 * it, as stock's own screen for the same row does. */
int FM_XppFocal_sliderLivePreview(void)
{
    return xpp_focal_own_list.range && xpp_focal_display_setting(xpp_focal_own_list.property);
}

#ifdef XPP_DISPLAY_OUTPUT_EVF
static int xpp_focal_slider_adjusts_finder(void)
{
    return xpp_focal_own_list.range &&
        (xpp_focal_own_list.property == XPP_FOCAL_PROP_EVF_BRIGHTNESS ||
         xpp_focal_own_list.property == XPP_FOCAL_PROP_EVF_COLOR);
}
#endif

/* The open scale adjusts the viewfinder while the LCD shows the menu. */
int FM_XppFocal_sliderNeedsFinder(void)
{
#ifdef XPP_DISPLAY_OUTPUT_EVF
    return xpp_focal_slider_adjusts_finder() && FM_xpp_window_panel() == FM_XPP_PANEL_LCD;
#else
    return 0;
#endif
}

/* With VIEW MODE on LCD ONLY the viewfinder stays dark at the eye, so its
 * scales could not be judged. As stock does for the same two settings, the eye
 * sensor works while one is open. It keeps working after the scale closes until
 * the eye leaves: without it the LCD would not come back. 1 while that is due. */
int FM_XppFocal_sliderFinderStep(int open)
{
#ifdef XPP_DISPLAY_OUTPUT_EVF
    extern volatile unsigned char ui_display_adjusting;
    static unsigned char ours;
    const int adjusts = open && xpp_focal_slider_adjusts_finder();
    const int lcd_only = xpp_menu_effective_key(XPP_FOCAL_PROP_DISPLAY_REC) == XPP_FOCAL_DISPLAY_REC_LCD;
    if (!ui_display_adjusting) {
        ours = 0;
        if (adjusts && lcd_only) ours = ui_display_adjusting = 1;
    } else if (ours && (!lcd_only || (!adjusts && FM_xpp_window_panel() == FM_XPP_PANEL_LCD))) {
        ours = ui_display_adjusting = 0;
    }
    return ours && !adjusts;
#else
    (void)open;
    return 0;
#endif
}

/* ---- Value editors (X70 value editor component) ------------------------
 *
 * The descriptors in editors.c read, format and apply the stock DATE/TIME,
 * TIME DIFFERENCE and INTERVAL values. The shared MenuEditor page owns the staged
 * values, field focus and pages. */
extern int FM_XppFocal_editorForTable(unsigned int table_id,
                                        const struct Focal_Editor **out);

static int xpp_focal_editor_append(char *out, unsigned int capacity, unsigned int *used,
                              const char *text)
{
    while (text && *text && *used + 1u < capacity) out[(*used)++] = *text++;
    if (capacity) out[*used < capacity ? *used : capacity - 1u] = 0;
    return 1;
}

/* Stock's three values for an ISO AUTO row, shared by the menu and Fn picker. */
int FM_XppFocal_isoAutoSummary(const struct menu_table *child, unsigned int key, char *out,
                               unsigned int capacity)
{
    const struct menu_table *sub;
    static const char *const label[3] = {"ISO BASE ", "ISO LIMIT ", " "};
    char text[FOCAL_TEXT_BYTES];
    unsigned int i, used = 0, value, resource;
    if (!out || !capacity || !child ||
        (child->id != XPP_FOCAL_EDITOR_ISO_AUTO_TABLE && child->id != XPP_FOCAL_FN_ISO_AUTO_TABLE))
        return 0;
    out[0] = 0;
    for (i = 0; i < 3u; ++i) {
        sub = (const struct menu_table *)child->rows[i].child;
        const unsigned int property = xpp_focal_iso_slot_property(key, i);
        if (!sub || !property) return 0;
        value = xpp_menu_effective_key(property);
        resource = FM_XppStock_valueResource(sub, value, XPP_FOCAL_MENU_OPTION_WORD);
        if (!FM_XppStock_rowText(resource, text)) return 0;
        xpp_focal_editor_append(out, capacity, &used, label[i]);
        xpp_focal_editor_append(out, capacity, &used, text);
        xpp_focal_editor_append(out, capacity, &used, "  ");
    }
    return 1;
}

/* `page` is the stock page the row is read for, 0 for a level Focal owns. */
static int xpp_focal_child_row(const struct xpp_focal_child_page *page,
                          const struct menu_table *table, unsigned int raw_row,
                          unsigned int visible_row, int known_state, struct Focal_Row *out)
{
    const int owned = !page;
    const struct menu_table *child;
    char text[FOCAL_TEXT_BYTES];
    unsigned int resource;
    memset(out, 0, sizeof *out);
#if XPP_FOCAL_HAS_MY_MENU
    const int my_menu_editor = !owned && FM_XppFocal_myMenuList(table) &&
        table->id != XPP_FOCAL_MY_MENU_SETTINGS_TABLE;
#else
    const int my_menu_editor = 0;
#endif
    /* Dynamic pages and the MY MENU editors use the REC caption column. */
    unsigned int word = my_menu_editor ||
        xpp_menu_focal_table_kind(table) == XPP_MENU_FOCAL_DYNAMIC_PAGE ?
        XPP_FOCAL_MENU_CAPTION_WORD : XPP_FOCAL_MENU_OPTION_WORD;
    if (!owned && page->stock_values) {
        const struct menu_resource *record = &table->resources[raw_row];
        if (table->property != XPP_FOCAL_Q_PROP_QUALITY)
            out->icon_vector = FM_XppStock_choiceArtwork(record);
        else
            out->icon_vector = xpp_focal_quality_icon((unsigned int)table->rows[raw_row].key);
        /* What tests read of a quality popup mirrored from stock: the row's
         * key and icon, in the popup's own order. */
        if (table->property == XPP_FOCAL_Q_PROP_QUALITY && visible_row < 64u) {
            FM_XppFocal_ownListProbe.keys[visible_row] = (unsigned int)table->rows[raw_row].key;
            FM_XppFocal_ownListProbe.icons[visible_row] = out->icon_vector;
            if (visible_row + 1u > FM_XppFocal_ownListProbe.count)
                FM_XppFocal_ownListProbe.count = visible_row + 1u;
            FM_XppFocal_ownListProbe.ready = 1;
        }
        if (FM_XppStock_choiceCaption(record, text))
            Focal_textSet(&out->label, text + (out->icon_vector && FM_XppFocal_captionGlyph(text) ? 3 : 0));
        if (out->icon_vector) FM_XppFocal_recordRowIcon(out->icon_vector);
        else FM_XppFocal_rowLeadingIcon(table, record, table->rows[raw_row].key, out);
        out->disabled = !xpp_menu_current_row_selectable(raw_row);
        return 1;
    }
    resource = 0;
#if XPP_FOCAL_HAS_MY_MENU
    if (my_menu_editor) resource = xpp_menu_my_menu_editor_label(table, raw_row);
#endif
    if (!resource) resource = table->resources[raw_row].words[word];
    if (!FM_XppStock_rowText(resource, text) &&
        ((!owned && page->kind == FM_XPP_CHILD_VALUES) ||
         !FM_XppStock_rowText(table->resources[raw_row].words[XPP_FOCAL_MENU_CAPTION_WORD], text)))
        return 0;
    Focal_textSet(&out->label, text);
    out->disabled = owned || page == &xpp_focal_covered ?
        (known_state >= 0 ? (unsigned int)known_state :
         FM_XppMenu_sectionRowState(table, raw_row)) == FM_XppMenu_DISABLED :
        !page->preview && !xpp_menu_current_row_selectable(raw_row);
    child = (const struct menu_table *)table->rows[raw_row].child;
    if (table->id == XPP_FOCAL_MENU_DISPLAY_CUSTOM_TABLE) {
        unsigned int property = xpp_focal_display_checkbox(table, child);
        /* Stock stores 1 for a hidden display item. */
        if (property)
            out->kind = xpp_menu_effective_key(property) != XPP_FOCAL_CHECKLIST_ON_KEY ?
                FOCAL_ROW_KIND_CHECKBOX_OFF : FOCAL_ROW_KIND_CHECKBOX_ON;
        return 1;
    }
    out->opens = child != 0 || table->id == XPP_FOCAL_MENU_RESET_TABLE;
    if (xpp_menu_focal_dynamic_row_heading(table, raw_row)) {
        out->action_kind = FOCAL_ITEM_HEADING;
        out->label_secondary = 1;
        out->disabled = out->opens = 0;
        return 1;
    }
    out->icon_vector = xpp_menu_focal_dynamic_row_icon(table, raw_row);
    if (!out->icon_vector) {
        out->icon_vector = xpp_menu_bkt_row_icon((unsigned int)table->rows[raw_row].key);
        if (out->icon_vector) FM_XppFocal_recordRowIcon(out->icon_vector);
    }
    /* The Fn chooser lists each function with stock's own icon, in the
     * caption word beside its name. */
    if (table->id == XPP_FN_CHOOSER_TABLE)
        out->icon_vector = FM_XppStock_valueResource(table,
            (unsigned int)table->rows[raw_row].key, XPP_FOCAL_MENU_CAPTION_WORD);
    out->value_differs = xpp_menu_focal_dynamic_row_differs(table, raw_row) != 0;
#if XPP_FOCAL_HAS_MY_MENU
    if (my_menu_editor) {
        /* Stock draws the MY MENU editors as text rows with enrollment marks. */
        out->icon_vector = 0;
        out->opens = 0;
        if (xpp_menu_my_menu_candidate_checked(table, table->rows[raw_row].key))
            out->value_vector = FM_XppFocal_BodyOwnedRole(FM_XPP_ARTWORK_CHECKMARK);
        return 1;
    }
#endif
    if (table->property == XPP_FOCAL_SECTION_PROPERTY)
        out->custom = xpp_focal_row_custom(table, raw_row, 4);
#ifdef XPP_FOCAL_MOUNT_LENS_TABLE
    /* A lens shows its own focal length; the page it opens has no value. */
    if (table->id == XPP_FOCAL_MOUNT_LENS_TABLE) {
        const unsigned int mm = FM_XppFocal_mountFocalLength((unsigned int)table->rows[raw_row].key);
        if (mm) {
            char *end = xpp_focal_put_unsigned(text, mm);
            memcpy(end, "mm", 3);
            FM_XppStock_setValueText(out, text);
        } else if (FM_XppStock_rowText(table->resources[raw_row].words[XPP_FOCAL_MENU_VALUE_WORD], text)) {
            FM_XppStock_setValueText(out, text);
        }
        return 1;
    }
#endif
    if (owned) {
        /* A value table may open a sub-page from a few of its rows (ISO's
         * AUTO columns) while the row itself still carries a value; the
         * header property, not the row shapes, decides whether this is a
         * section list (property 6). */
        if (child && child->property && child->property != XPP_FOCAL_SECTION_PROPERTY) {
            /* Every Fn button opens the same chooser table, whose header names
             * Fn1's property; the row's own slot is UI_SETP_FUNC_SET + row. */
            FM_XppStock_rowValue(table->id, child,
                                xpp_focal_choice_property(table, child, raw_row), out);
        }
    } else if (page->kind == FM_XPP_CHILD_VALUES) {
        if (xpp_menu_focal_table_kind(table) != XPP_MENU_FOCAL_CHOICES) {
            resource = table->resources[raw_row].words[XPP_FOCAL_MENU_VALUE_WORD];
            if (FM_XppStock_rowText(resource, text)) FM_XppStock_setValueText(out, text);
        }
    } else if (child && child->property && child->property != XPP_FOCAL_SECTION_PROPERTY) {
        if (xpp_menu_focal_table_kind(child) != XPP_MENU_FOCAL_OTHER) {
            FM_XppStock_rowValue(table->id, child, child->property, out);
        } else {
            unsigned int value = xpp_menu_effective_key(child->property);
            resource = FM_XppStock_valueResource(child, value, XPP_FOCAL_MENU_VALUE_WORD);
            if (FM_XppStock_rowText(resource, text)) FM_XppStock_setValueText(out, text);
        }
    }
    if (word == XPP_FOCAL_MENU_CAPTION_WORD)
        out->opens = xpp_menu_focal_dynamic_row_opens(table, raw_row, out->opens);
    return 1;
}

int FM_XppMenu_readSectionRow(const struct menu_table *table, unsigned int raw,
                             struct Focal_Row *out)
{
    return xpp_focal_child_row(0, table, raw, 0, -1, out);
}

int FM_XppMenu_readSectionRowWithState(const struct menu_table *table, unsigned int raw,
                                      unsigned int state, struct Focal_Row *out)
{
    return xpp_focal_child_row(0, table, raw, 0, (int)state, out);
}

/* Row `visible` of the owned level, with the value stock shows for it. */
int FM_XppFocal_menuChildRow(unsigned int visible_row, struct Focal_Row *out)
{
    const struct menu_table *table;
    unsigned int raw_row;
    int owned = xpp_focal_level_depth &&
        (!xpp_focal_child.table || xpp_menu_current_table() != xpp_focal_child.table);
    if (owned) {
        table = xpp_focal_level_table();
        if (!table || !out || visible_row >= xpp_focal_level_rows) return 0;
        raw_row = xpp_focal_level_map[visible_row];
    } else {
        table = xpp_focal_child.table;
        if (!table || !out || xpp_menu_current_table() != table) return 0;
        if (xpp_focal_child.preview) {
            table = xpp_focal_child.preview;
            raw_row = visible_row;
        } else {
            raw_row = xpp_menu_current_visible_row(visible_row);
        }
        if (raw_row >= xpp_focal_child.raw_rows) return 0;
    }
    return xpp_focal_child_row(owned ? 0 : &xpp_focal_child, table, raw_row, visible_row, -1, out);
}

/* Row `visible_row` of the page Focal mirrors, under a value list too. */
int FM_XppFocal_menuPageRow(unsigned int visible_row, struct Focal_Row *out)
{
    const struct menu_table *table = xpp_focal_covered.table;
    if (!FM_XppFocal_menuCoveredKey()) return FM_XppFocal_menuChildRow(visible_row, out);
    if (!out) return 0;
    for (unsigned int raw = 0; raw < xpp_focal_covered.raw_rows; ++raw) {
        if (FM_XppMenu_sectionRowState(table, raw) == FM_XppMenu_HIDDEN) continue;
        if (!visible_row--) return xpp_focal_child_row(&xpp_focal_covered, table, raw, 0, -1, out);
    }
    return 0;
}

int FM_XppFocal_menuOptionRow(unsigned int row, struct Focal_Row *out)
{
    if (xpp_focal_own_list.table || xpp_focal_own_list.item)
        return xpp_focal_own_list_row(row, out);
    return FM_XppFocal_menuChildRow(row, out);
}

unsigned int FM_XppFocal_menuTabPageSize(unsigned int tab)
{
    return FM_XppStock_tabPageSize(tab);
}

unsigned int FM_XppFocal_menuRowKey(unsigned int tab, unsigned int row)
{
    return FM_XppMenu_rowKey(tab, row);
}

static int xpp_focal_value_override(const struct menu_table *child, unsigned int value,
                               struct Focal_Row *out)
{
    if (!child) return 0;
    if (Focalized_xt20LutValue && Focalized_xt20LutValue(child, out)) return 1;
    if (Focalized_xt20LutRowLocked && Focalized_xt20LutRowLocked(out->label.utf8)) {
        FM_XppStock_setValueText(out, "LUT");
        return 1;
    }
    if (child->id == XPP_FOCAL_EDITOR_ISO_TABLE) {
        char text[FOCAL_TEXT_BYTES];
        const unsigned int resource =
            FM_XppStock_valueResource(child, value, XPP_FOCAL_MENU_VALUE_WORD);
        if (!FM_XppStock_rowText(resource, text)) return 0;
        FM_XppStock_setValueText(out, text);
        return 1;
    }
#ifdef XPP_FOCAL_PROP_EVF_BRIGHTNESS_MODE
    /* MANUAL's record has only its choice caption, not a current value. */
    if (child->property == XPP_FOCAL_PROP_EVF_BRIGHTNESS_MODE && value) {
        char text[FOCAL_TEXT_BYTES];
        if (!FM_XppStock_rowText(FM_XppStock_valueResource(child, value,
                                     XPP_FOCAL_MENU_OPTION_WORD), text))
            return 0;
        FM_XppStock_setValueText(out, text);
        return 1;
    }
#endif
#ifdef XPP_SETP_WB
    /* WHITE BALANCE shows the chosen type's own icon, as stock's menu does;
     * AUTO's record holds the word AUTO instead. The icon is drawn at the
     * left of a wide canvas, so the row trims it to its painted width (the
     * picker's compact artwork ids draw something else in a row). */
    if (child->property == XPP_SETP_WB) {
        const unsigned int artwork =
            FM_XppStock_valueResource(child, value, XPP_FOCAL_MENU_VALUE_WORD);
        if ((artwork >> 24) != 0xffu) return 0;
        FM_XppFocal_recordRowIcon(artwork);
        out->value_vector = artwork;
        out->value_vector_trim = 1;
        return 1;
    }
#endif
    if (child->id == XPP_FN_CHOOSER_TABLE) {
        /* A stock function's name starts with its icon's glyph. A mod
         * function's name has none: its icon is the record's artwork. */
        char text[FOCAL_TEXT_BYTES];
        const unsigned int artwork =
            FM_XppStock_valueResource(child, value, XPP_FOCAL_MENU_CAPTION_WORD);
        if ((artwork >> 24) != 0xffu ||
            (FM_XppStock_rowText(FM_XppStock_valueResource(child, value,
                                     XPP_FOCAL_MENU_OPTION_WORD), text) &&
             FM_XppFocal_captionGlyph(text)))
            return 0;
        FM_XppFocal_recordRowIcon(artwork);
        out->value_vector = artwork;
        return 1;
    }
    if (child->property != XPP_FOCAL_Q_PROP_QUALITY) return 0;
    const unsigned int icon = xpp_focal_quality_icon(xpp_focal_quality_shown(value));
    if (!icon) return 0;
    out->value_vector = icon;
    return 1;
}

static unsigned int xpp_focal_value_artwork_fallback(const struct menu_table *child, unsigned int row)
{
    if (!child) return 0;
    /* The Fn chooser's rows carry the function's icon in the caption word:
     * a button's row shows the icon of the function it holds. */
    if (child->id == XPP_FN_CHOOSER_TABLE && row < FM_XppStock_tableRows(child))
        return FM_XppStock_valueResource(child,
            (unsigned int)child->rows[row].key, XPP_FOCAL_MENU_CAPTION_WORD);
    if (child->property == XPP_SETP_PIXEL)
        return row < 3u ? xpp_focal_pixel_size_icon(row) : 0;
    /* A value stock has no words for (the AE, ISO and WHITE BALANCE BKT
     * steps): the artwork stock's own row draws. */
    if (row >= FM_XppStock_tableRows(child)) return 0;
    const unsigned int artwork = child->resources[row].words[XPP_FOCAL_MENU_VALUE_WORD];
    if ((artwork >> 24) != 0xffu) return 0;
    FM_XppFocal_recordRowIcon(artwork);
    return artwork;
}

static unsigned int xpp_focal_checkmark(void)
{
    return FM_XppFocal_BodyOwnedRole(FM_XPP_ARTWORK_CHECKMARK);
}

static int xpp_focal_stock_row_custom(const struct menu_table *table, unsigned int raw)
{
    return xpp_focal_row_custom(table, raw, 4);
}

static unsigned int xpp_focal_choice_key(unsigned int row)
{
    if (row >= xpp_focal_own_list.count) return ~0u;
    return xpp_focal_own_list.table->rows[xpp_focal_own_list.raw[row]].key;
}

const struct FM_XppStockMenuHost fm_xpp_stock_menu_host = {
#if XPP_FOCAL_HAS_MY_MENU
    .my_table = xpp_menu_my_menu_presented_tab,
    .my_merged_table = &xpp_menu_my_menu_table,
    .my_count = xpp_menu_my_menu_row_count,
#endif
    .stock_text = FM_XppFocal_stockText,
    .value_text = FM_XppFocal_valueText,
    .value_override = xpp_focal_value_override,
    .value_artwork_fallback = xpp_focal_value_artwork_fallback,
    .plain_choice_table = xpp_focal_pixel_size_table,
    .checkmark = xpp_focal_checkmark,
    .row_custom = xpp_focal_stock_row_custom,
    .choice_property = xpp_focal_choice_property,
    .choice_open = xpp_focal_choice_open,
    .choice_key = xpp_focal_choice_key,
    .choice_count = FM_XppFocal_ownListCount,
    .choice_row = FM_XppFocal_menuOptionRow,
    .choice_apply = FM_XppFocal_ownListApply,
    .choice_preview = FM_XppFocal_ownListPreview,
    .choice_range = xpp_focal_choice_range,
    .choice_is_range = xpp_focal_choice_is_range,
#if XPP_FOCAL_HAS_IQ_PICKER
    .live_row = Focalized_xt20LiveRow,
    .live_open = Focalized_xt20LiveOpen,
    .live_close = Focalized_xt20LiveClose,
    .live_count = Focalized_xt20LiveCount,
    .live_key = Focalized_xt20LiveKey,
    .live_option = Focalized_xt20LiveOptionRow,
    .live_preview = Focalized_xt20LivePreview,
    .live_apply = Focalized_xt20LiveApply,
#endif
};

static unsigned char xpp_focal_tab_status[XPP_FOCAL_MENU_MAX_ROWS];
static unsigned short xpp_focal_visible_to_raw[XPP_FOCAL_MENU_MAX_ROWS];

struct FM_XppStockTabState fm_xpp_stock_tab_state = {
    .status = xpp_focal_tab_status,
    .visible_to_raw = xpp_focal_visible_to_raw,
    .tab = ~0u,
};

static const struct FM_XppStockTab xpp_focal_stock_tabs[] = {
    XPP_FOCAL_MENU_TABS
};

_Static_assert(sizeof xpp_focal_stock_tabs / sizeof xpp_focal_stock_tabs[0] == XPP_FOCAL_MENU_TAB_CAPACITY,
               "stock tabs must fit the menu model probe");

static const unsigned short xpp_focal_stock_screens[] = {
    XPP_FOCAL_STOCK_SCREENS
};

#if XPP_FOCAL_HAS_MY_MENU
extern char my_menu_setting_table[];
#endif

const struct FM_XppStockMenu fm_xpp_stock_menu = {
    .tabs = xpp_focal_stock_tabs,
    .tab_count = sizeof xpp_focal_stock_tabs / sizeof xpp_focal_stock_tabs[0],
    .my_tab = XPP_FOCAL_MENU_MY_TAB,
    .my_title = XPP_FOCAL_MENU_MY_TITLE,
#if XPP_FOCAL_HAS_MY_MENU
    .my_settings_table = (const struct menu_table *)my_menu_setting_table,
#endif
    .my_empty_key = XPP_FOCAL_MENU_MY_EMPTY_KEY,
    .message_limit = XPP_FOCAL_MESSAGE_LIMIT,
    .direct_text_limit = XPP_FOCAL_DIRECT_TEXT_LIMIT,
    .title_word = XPP_FOCAL_MENU_TITLE_WORD,
    .caption_word = XPP_FOCAL_MENU_CAPTION_WORD,
    .value_word = XPP_FOCAL_MENU_VALUE_WORD,
    .option_word = XPP_FOCAL_MENU_OPTION_WORD,
    .strip_art_word = XPP_FOCAL_MENU_STRIP_ART_WORD,
    .max_rows = XPP_FOCAL_MENU_MAX_ROWS,
    .fn_rows = XPP_FOCAL_FN_CHOOSER_MAX_ROWS + 1u,
    .option_rows = XPP_FOCAL_OPTION_MAX_ROWS + 1u,
    .rows_per_page = XPP_FOCAL_MENU_ROWS_PER_PAGE,
    .section_property = XPP_FOCAL_SECTION_PROPERTY,
    .axis_min_rows = XPP_FOCAL_AXIS_MIN_ROWS,
    .value_max_width = XPP_FOCAL_VALUE_MAX_WIDTH,
    .blocked_header_offset = offsetof(struct menu_table, zero),
    .blocked_header_mask = ~0u,
    .reset_table = XPP_FOCAL_MENU_RESET_TABLE,
    .checklist_table = XPP_FOCAL_MENU_DISPLAY_CUSTOM_TABLE,
    .custom_picker_table = XPP_FOCAL_MENU_CUSTOM_PICKER_TABLE,
    .preview_parent = XPP_FOCAL_MENU_DRIVE_TABLE,
#ifdef XPP_SETP_MOVIE_MODE
    .picture_rate_property = XPP_SETP_MOVIE_MODE,
#endif
    .stock_screens = xpp_focal_stock_screens,
    .stock_screen_count = sizeof xpp_focal_stock_screens / sizeof xpp_focal_stock_screens[0],
};

/* 1 while Focal draws the menus: 0 when HIDE FEATURES leaves them to stock. */
int FM_XppFocal_menuShown(void)
{
    return !FM_FEATURE_HIDDEN();
}
