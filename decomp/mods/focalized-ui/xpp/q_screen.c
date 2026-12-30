#include "x70mod.h"
#include "tap_navigation.h"
#include "stock_text.h"
/* The X-T20 2.11 Q (quick) menu's X-T20 side, and the Q editor
 * (EDIT/SAVE QUICK MENU) in X70's Focal look.
 *
 * Q menu: stock's own table (id 2, section property 6, sixteen rows in reading
 * order) is read by lib/focal/xpp-menu-model/xpp/q.c for every X-Processor Pro body and
 * drawn by focalized-ui/q_menu_view.c. What this file adds is what this body's
 * stock differs in: the custom-setting slot's value, stock's override icons
 * (0x024fac70: the focus switch's MF, RAW-only IMAGE SIZE, face photometry),
 * and the body's own focus and dial paths (root.c's tap machinery).
 *
 * Q editor: table 347 (RECMENU_QMENU_SET_TBL, property 0x160, 16 slots) shows
 * the 4x4 slot grid with coordinates A1..D4 and each slot's assigned badge
 * from table 460 (RECMENU_QMENU_SELECT1_TBL, property 0x161). Table 460 opens
 * as a Focal option sheet over the grid showing the current checkmark and
 * holder coordinates for functions assigned elsewhere. The page itself is
 * shared (q_assignment_view.c); what this file adds is the body's data: the
 * slots' badges measured down to their ink, their captions, the visible
 * choice rows and stock's own cursor.
 *
 * Read-only: every key and setting write stays stock's; Focal follows
 * menu_node and drives touch through lib/menu key posts. */
#include "focal_components.h"
#include "focal_footer.h"
#include "focal_q_menu.h"
#include "OptionList.h"
#include "../q_assignment_view.h"
#include "../assignment_tabs.h"
#include "../fn_setting.h"
#include "xpp_focal_menu.h"
#include "row_artwork.h"
#include "xpp_menu_cursor.h"
#include "../q_menu_view.h"
#include "xpp_focal_q.h"
#include "xpp_menu_layout.h"
#include "xpp_menu_entries.h"
#include "xpp_menu_lists.h"
#include <limits.h>
#include <string.h>

enum {
    XPP_FOCAL_Q_KEY = XPP_FOCAL_Q_TABLE,
    XPP_FOCAL_Q_ROW_END = INT_MAX - 1,
    XPP_FOCAL_Q_TEXT_CAP = 20,
    /* Stock properties with Q tile special value rules. */
    XPP_FOCAL_PROP_PIXEL = XPP_SETP_PIXEL,
    XPP_FOCAL_PROP_QUALITY = XPP_FOCAL_Q_PROP_QUALITY,
    XPP_FOCAL_PROP_FOCUS = XPP_FOCAL_Q_PROP_FOCUS,
    XPP_FOCAL_PROP_FOCUS_MOVIE = XPP_FOCAL_Q_PROP_FOCUS_MOVIE,
    XPP_FOCAL_PROP_PHOTOMETRY = XPP_SETP_PHOTOMETRY,
    XPP_FOCAL_PROP_FOCUS_AREA = XPP_FOCAL_Q_PROP_FOCUS_AREA,
    XPP_FOCAL_PROP_FACE_DETECT = XPP_FOCAL_Q_PROP_FACE_DETECT,
    /* Q editor tables and properties. */
    /* Bound of the function list's walk: stock's rows (31 on the X-T20) and
     * one per mod entry. The list ends at its own end row before that. */
    XPP_FOCAL_QEDIT_MAX_CHOICES = 64 + XPP_MENU_ENTRIES,
    XPP_FOCAL_QEDIT_TEXT_CAP = 16,
};

/* Target symbols (xt20-211.json) and shared Focal/menu helpers. */
extern volatile unsigned char input_focus_mode;
extern volatile unsigned char movie_drive;
extern volatile unsigned char input_settings[];
extern struct menu_table quick_menu_item_table;
extern __attribute__((long_call)) unsigned long long ui_property_value(unsigned int property);
extern __attribute__((long_call)) unsigned int setp_get_body(unsigned int property,
                                                             unsigned int flags);
extern __attribute__((long_call)) unsigned int conv_lookup_body(unsigned int property,
                                                                unsigned int value,
                                                                unsigned int from,
                                                                unsigned int to);
extern unsigned int menucom_request(unsigned int property, unsigned int value);
extern void FM_XppFocal_rowLeadingIcon(const struct menu_table *table,
                                        const struct menu_resource *record,
                                        unsigned int key, struct Focal_Row *row);
extern int x70_vectors_measure(unsigned int id, unsigned int height, unsigned int *width);
/* The parse/raster predicate vector preparation itself runs (lib/vectors). */
extern int x70_vectors_ink_bounds(unsigned int id, unsigned int height,
                                  unsigned int canvas_width, unsigned int canvas_height,
                                  unsigned int *left, unsigned int *top,
                                  unsigned int *right, unsigned int *bottom);
extern unsigned int FM_xpp_window_front(void);

static const struct Focal_Grid xpp_focal_q_grid = {FOCAL_QUICK_MENU_GRID_LAYOUT};

/* The editor's grid: the Q layout with the slots' coordinates. */
static const struct Focal_Grid xpp_focal_qedit_grid = {
    FOCAL_QUICK_MENU_GRID_LAYOUT, .coordinates = 1,
};

/* Q's data as the shared page last read it. */
static struct Focalized_QContent xpp_focal_q_content;

static struct {
    unsigned int mode; /* 0 closed, 1 slot grid (347), 2 function sheet (460), 3 a held Fn button's (461) */
    unsigned int slot;
    unsigned int covering;
    unsigned int slot_key[XPP_FOCAL_Q_TILES];
    /* Each slot's badge as the shared page draws it: stock's canvas measured
     * down to its painted columns. A stock window must be in front for stock
     * to paint the canvases, so the badge is only drawn then. */
    struct Focalized_QArtwork art[XPP_FOCAL_Q_TILES];
    char slot_text[XPP_FOCAL_Q_TILES][XPP_FOCAL_QEDIT_TEXT_CAP];
    struct Focal_Row title;
    struct Focal_Row sheet_title;
    const struct menu_table *list_table;
    unsigned int list_rows, list_cursor, list_serial, list_revision;
    int list_current;
    /* The list is sorted into tabs (assignment_tabs.h) and the page moves its
     * cursor; the tile then shows the function in focus (its badge). */
    unsigned int tabs;
    struct Focalized_QArtwork shown;
    struct Focal_Row shown_title;
    /* Two slots trade functions: stock goes through the other slot's list too,
     * which the page does not show. Counts the lists still to come. */
    unsigned int swapping;
} xpp_focal_qedit;

/* The editor's page as this body clears and fills it, every pass. */
static struct Focalized_QAssignmentView xpp_focal_qedit_view X70_DATA_REGION_BULK(xpp_focal_qedit_view);

/* ---- Shared helpers ----------------------------------------------------- */

static void xpp_focal_q_art_measure(struct Focalized_QArtwork *art)
{
    unsigned int height = xpp_focal_q_grid.icon_size;
    if (x70_vectors_measure(art->id, height, &art->width) || !art->width)
        art->width = height;
    art->height = height;
    art->kind = FOCALIZED_Q_VALUE_VECTOR;
    if (!FM_XppQ_artworkInk(art->id, art->width, &art->left, &art->ink)) {
        art->left = 0;
        art->ink = art->width;
    }
}

/* Stock artwork Focal can measure and read at the tile's icon size. A mod may
 * give a value artwork Focal's vector source cannot size or parse; drawing it
 * anyway failed the whole page's vector preparation. Such a value falls back
 * to its text. The ink probe is the same parse/ink step vector preparation
 * runs before it rasterizes. */
static int xpp_focal_q_art_drawable(unsigned int id)
{
    unsigned int width = 0;
    return FM_XppQ_drawableWidth(id, xpp_focal_q_grid.icon_size, &width);
}

/* ---- Q menu (stock's table 2) ------------------------------------------ */

/* Stock's Q table: table ID 2 with a section property and a value table on
 * every one of its sixteen rows. A slot the menu engine assigned to a mod may
 * have no usable value table (a hidden entry, or a slot the engine has not
 * refreshed); the owner still names what the tile shows, so the page follows
 * it into the shared read instead of giving the whole screen back to stock. */
int FM_XppFocal_qTable(const void *opaque, unsigned int key)
{
    const struct menu_table *table = opaque;
    unsigned int row;
    if (key != XPP_FOCAL_Q_KEY || !table || table->id != XPP_FOCAL_Q_KEY ||
        table->property != XPP_FOCAL_Q_SECTION_PROPERTY || !table->rows || !table->resources)
        return 0;
    for (row = 0; row < XPP_FOCAL_Q_TILES; ++row) {
        const struct menu_table *child = (const struct menu_table *)table->rows[row].child;
        if ((unsigned int)table->rows[row].key == XPP_FOCAL_Q_ROW_END) return 0;
        if (!child || !child->property || !child->rows || !child->resources) {
            if (xpp_menu_assigned(1, row) < 0) return 0;
        }
    }
    return 1;
}

/* Stock's special cyan override icons drawn by 0x024fac70 when the setting
 * is overridden by the focus switch, RAW-only quality, or face detection. */
static unsigned int xpp_focal_q_override_icon(unsigned int prop)
{
    if ((prop == XPP_FOCAL_PROP_FOCUS && movie_drive != XPP_FOCAL_Q_RECORD_MODE_MOVIE) ||
        (prop == XPP_FOCAL_PROP_FOCUS_MOVIE && movie_drive == XPP_FOCAL_Q_RECORD_MODE_MOVIE)) {
        if (input_focus_mode == XPP_FOCAL_Q_MANUAL_FOCUS_MODE) return XPP_FOCAL_Q_ICON_MF;
    } else if (prop == XPP_FOCAL_PROP_PIXEL) {
        if ((unsigned int)ui_property_value(XPP_FOCAL_PROP_QUALITY) == XPP_FOCAL_Q_RAW_QUALITY_KEY)
            return XPP_FOCAL_Q_ICON_RAW_SIZE;
    } else if (XPP_FOCAL_PROP_PHOTOMETRY && prop == XPP_FOCAL_PROP_PHOTOMETRY) {
        if ((unsigned int)ui_property_value(XPP_FOCAL_PROP_FACE_DETECT) == XPP_FOCAL_Q_FACE_METERING_KEY &&
            input_settings[XPP_FOCAL_Q_FACE_MODE_OFFSET] != XPP_FOCAL_Q_FACE_MODE_EXCLUDED &&
            (unsigned int)ui_property_value(XPP_FOCAL_PROP_FOCUS_AREA) < XPP_FOCAL_Q_FACE_FOCUS_AREA_LIMIT)
            return XPP_FOCAL_Q_ICON_FACE_PHOTOMETRY;
    }
    return 0;
}

int Focalized_qBodyOverride(unsigned int setting, unsigned int value,
                            struct Focalized_QArtwork out[2])
{
    const unsigned int icon = xpp_focal_q_override_icon(setting);
    unsigned int left = 0, top = 0, right = 0, bottom = 0;
    (void)value;
    if (!icon) return 0;
    memset(out, 0, 2 * sizeof *out);
    out[0].id = icon;
    out[0].kind = FOCALIZED_Q_VALUE_VECTOR;
    out[0].height = xpp_focal_q_grid.icon_size;
    if (x70_vectors_measure(icon, out[0].height, &out[0].width) || !out[0].width)
        out[0].width = out[0].height;
    if (!x70_vectors_ink_bounds(icon, out[0].height, out[0].width, out[0].height,
                                &left, &top, &right, &bottom) && right > left) {
        out[0].left = left;
        out[0].ink = right - left;
    }
    return 1;
}

/* Stock's ISO letters paint rows 1..12 of the piece, its digits 17..44; an
 * AUTO value's badge shares the letters' rows, beside them. The label stands
 * above when it keeps to the piece's upper half and the number reaches below
 * it (NR, Color and Sharp badges span the digits' rows instead). */
int Focalized_qBodyLabelAbove(const struct Focalized_QArtwork *label,
                              const struct Focalized_QArtwork *number)
{
    unsigned int top, bottom, number_top, number_bottom;
    if (label->kind != FOCALIZED_Q_VALUE_VECTOR || number->kind != FOCALIZED_Q_VALUE_VECTOR ||
        label->height != number->height ||
        !FM_XppQ_artworkRows(label->id, label->height, &top, &bottom) ||
        !FM_XppQ_artworkRows(number->id, number->height, &number_top, &number_bottom))
        return 0;
    return bottom * 2u <= label->height && number_bottom > bottom + 4u;
}

#ifdef XPP_FOCAL_Q_SESSION
#include "xpp_menu_cursor.h"
/* root.c: the Focal-owned Q session takes the step itself. */
extern int FM_XppFocal_qSessionFocus(unsigned int tile);
extern int FM_XppFocal_qSessionDial(int direction);
extern int FM_XppFocal_qSessionSlot(unsigned int slot);
extern int FM_XppFocal_qSessionChoose(unsigned int row);
extern int FM_XppFocal_qSessionDismiss(void);
extern int FM_XppFocal_qSessionEditing(void);
extern int FM_XppFocal_qSessionSwap(unsigned int theirs, unsigned int slot, unsigned int ours, unsigned int own);
int FM_XppFocal_qSync(const void *opaque, unsigned int row);
#endif

void Focalized_qBodyFocus(unsigned int tile)
{
#ifdef XPP_FOCAL_Q_SESSION
    if (FM_XppFocal_qSessionFocus(tile)) return;
#endif
    FM_XppFocal_tapQTile(tile);
}

/* Stock's Q values are filled plates with cut-out letters: a tile drawing one
 * on the grid's raised face shows a white box, so the focused tile keeps the
 * picker's well under it, as the X-T20 screen always drew its values. */
int Focalized_qBodyValueWell(void)
{
    return 1;
}

int Focalized_qBodyAdjust(int direction)
{
#ifdef XPP_FOCAL_Q_SESSION
    if (FM_XppFocal_qSessionDial(direction)) {
        (void)FM_XppFocal_qSync(menu_node.table, menu_node.row);
        return 1;
    }
#endif
    /* The tap machinery posts stock's own dial key; stock takes the step a
     * frame later, so this is never reported as taken now. */
    if (FM_XppFocal_tapQBusy()) return 0;
    FM_XppFocal_tapQDial(direction);
    return 0;
}

/* Read stock's Q through the shared reader. 1 when something shown changed. */
int FM_XppFocal_qSync(const void *opaque, unsigned int row)
{
    struct Focalized_QContent content;
    int changed;
    (void)row;
    if (!FM_XppFocal_qTable(opaque, XPP_FOCAL_Q_KEY)) return 0;
    Focalized_qRead(&content);
    changed = memcmp(&content, &xpp_focal_q_content, sizeof content) != 0;
    if (!changed && !Focalized_QViewDriving()) return 0;
    if (changed) xpp_focal_q_content = content;
    Focalized_QViewSamplePage(&xpp_focal_q_content, FOCALIZED_Q_STRIP);
    return changed;
}

const struct Focalized_QContent *FM_XppFocal_qContent(void)
{
    return &xpp_focal_q_content;
}

/* The Q page, entered through its page pointer (cold text on the X-T20). */
void FM_XppFocal_qScreen(void)
{
    Focalized_QViewDrawPage(&xpp_focal_q_content);
}

void FM_XppFocal_qReset(void)
{
    memset(&xpp_focal_q_content, 0, sizeof xpp_focal_q_content);
    Focalized_QViewReset();
}

/* ---- Q editor (EDIT/SAVE QUICK MENU: Tables 347 & 460) ------------------ */

int FM_XppFocal_qEditGridTable(const void *opaque, unsigned int key)
{
    const struct menu_table *table = opaque;
    return key == XPP_Q_GRID_TABLE && table && table->id == XPP_Q_GRID_TABLE &&
        table->property == XPP_Q_GRID_PROPERTY && table->rows != 0;
}

int FM_XppFocal_qEditListTable(const void *opaque, unsigned int key)
{
    const struct menu_table *table = opaque;
    return key == XPP_Q_ASSIGNMENT_TABLE && table && table->id == key &&
        table->property == XPP_Q_PROPERTY && table->rows && table->resources;
}

static unsigned int xpp_focal_qedit_slot_key(unsigned int slot)
{
    unsigned int raw = setp_get_body(XPP_Q_PROPERTY + slot, 0u);
    if (xpp_menu_assigned(1, slot) >= 0) return raw;
    return conv_lookup_body(XPP_Q_PROPERTY, raw, 1u, 0u);
}

static int xpp_focal_qedit_find_row(const struct menu_table *table, unsigned int key)
{
    unsigned int i;
    if (!table || !table->rows) return -1;
    for (i = 0; i < XPP_FOCAL_QEDIT_MAX_CHOICES; ++i) {
        unsigned int rk = (unsigned int)table->rows[i].key;
        if (rk == XPP_FOCAL_Q_ROW_END) break;
        if (rk == key) return (int)i;
    }
    return -1;
}

/* A row's title, or its caption when it has none. */
static int xpp_focal_qedit_caption(const struct menu_table *items, int row, char *out, unsigned int size)
{
    char buf[FOCAL_TEXT_BYTES];
    const unsigned int *words = items->resources[row].words;
    const unsigned int word = words[XPP_FOCAL_Q_TITLE_WORD] ? words[XPP_FOCAL_Q_TITLE_WORD] : words[XPP_FOCAL_Q_CAPTION_WORD];
    if (!word || !FM_XppFocal_valueText(word, buf, sizeof buf)) return 0;
    FM_XppQ_copyCaption(buf, out, size);
    return 1;
}

static void xpp_focal_qedit_title_of(struct Focal_Row *out, unsigned int slot,
                                     const struct menu_table *items, int idx)
{
    char stripped[FOCAL_TEXT_BYTES], coord[4];
    memset(out, 0, sizeof *out);
    if (idx >= 0 && items->resources && xpp_focal_qedit_caption(items, idx, stripped, sizeof stripped))
        Focal_textSet(&out->label, stripped);
    Focal_Grid_coordinate(coord, &xpp_focal_q_grid, slot);
    Focal_textSet(&out->value, coord);
}

static void xpp_focal_qedit_set_title(struct Focal_Row *out, unsigned int slot,
                                      const struct menu_table *items)
{
    xpp_focal_qedit_title_of(out, slot, items,
                             xpp_focal_qedit_find_row(items, xpp_focal_qedit.slot_key[slot]));
}

static int xpp_focal_qedit_refresh_slots(unsigned int slot, unsigned int new_mode)
{
    const struct menu_table *items = &quick_menu_item_table;
    struct Focalized_QArtwork art[XPP_FOCAL_Q_TILES];
    unsigned int keys[XPP_FOCAL_Q_TILES];
    char text[XPP_FOCAL_Q_TILES][XPP_FOCAL_QEDIT_TEXT_CAP];
    unsigned int s, covering = FM_xpp_window_front() != 0;
    int changed;
    if (!items->rows || !items->resources) return 0;
    memset(art, 0, sizeof art);
    memset(keys, 0, sizeof keys);
    memset(text, 0, sizeof text);
    for (s = 0; s < XPP_FOCAL_Q_TILES; ++s) {
        int idx;
        keys[s] = xpp_focal_qedit_slot_key(s);
        idx = xpp_focal_qedit_find_row(items, keys[s]);
        if (idx < 0) continue;
        unsigned int badge = items->resources[idx].words[XPP_FOCAL_Q_ASSIGN_BADGE_WORD];
        if ((badge >> 24) == 0xffu && xpp_focal_q_art_drawable(badge)) {
            art[s].id = badge;
        } else {
            (void)xpp_focal_qedit_caption(items, idx, text[s], sizeof text[s]);
        }
    }
    changed = xpp_focal_qedit.mode != new_mode || xpp_focal_qedit.slot != (slot & (XPP_FOCAL_Q_TILES - 1u)) ||
        xpp_focal_qedit.covering != covering ||
        memcmp(keys, xpp_focal_qedit.slot_key, sizeof keys) != 0 ||
        memcmp(text, xpp_focal_qedit.slot_text, sizeof text) != 0;
    for (s = 0; s < XPP_FOCAL_Q_TILES && !changed; ++s)
        if (art[s].id != xpp_focal_qedit.art[s].id) changed = 1;
    xpp_focal_qedit.covering = covering;
    if (!changed) return 0;
    for (s = 0; s < XPP_FOCAL_Q_TILES; ++s) {
        if (art[s].id) {
            if (art[s].id == xpp_focal_qedit.art[s].id && xpp_focal_qedit.art[s].width)
                art[s] = xpp_focal_qedit.art[s];
            else xpp_focal_q_art_measure(&art[s]);
        }
    }
    memcpy(xpp_focal_qedit.art, art, sizeof art);
    memcpy(xpp_focal_qedit.slot_key, keys, sizeof keys);
    memcpy(xpp_focal_qedit.slot_text, text, sizeof text);
    xpp_focal_qedit.slot = slot & (XPP_FOCAL_Q_TILES - 1u);
    xpp_focal_qedit.mode = new_mode;
    xpp_focal_qedit_set_title(&xpp_focal_qedit.title, xpp_focal_qedit.slot, items);
    return 1;
}

int FM_XppFocal_qEditSyncGrid(const void *opaque, unsigned int row)
{
    if (!FM_XppFocal_qEditGridTable(opaque, XPP_Q_GRID_TABLE)) return 0;
    if (xpp_focal_qedit.list_table && xpp_focal_qedit.swapping) --xpp_focal_qedit.swapping;
    if (xpp_focal_qedit.tabs) Focalized_assignmentClose();
    xpp_focal_qedit.tabs = 0;
    xpp_focal_qedit.list_table = 0;
    xpp_focal_qedit.list_rows = 0;
    return xpp_focal_qedit_refresh_slots(row & (XPP_FOCAL_Q_TILES - 1u), 1u);
}

static int xpp_focal_qedit_open_tabs(void);
static void xpp_focal_qedit_show_focus(void);
static void xpp_focal_qedit_tabs_chosen(void *context, unsigned int row);

int FM_XppFocal_qEditSyncList(const void *opaque, unsigned int cursor, unsigned int rows)
{
    const struct menu_table *table = opaque;
    unsigned int slot = (*XPP_UI_INFO_QUICK_SLOT) & (XPP_FOCAL_Q_TILES - 1u);
    int current = -1, changed;
    unsigned int i;
    if (!FM_XppFocal_qEditListTable(table, XPP_Q_ASSIGNMENT_TABLE) || !rows) return 0;
    if (xpp_focal_qedit.swapping == 1u) {
        /* The other slot's list, on the way of a swap. */
        xpp_focal_qedit.list_table = table;
        return 0;
    }
    if (xpp_focal_qedit.tabs && xpp_focal_qedit.list_table == table &&
        xpp_focal_qedit.list_rows == rows && xpp_focal_qedit.slot == slot)
        return 0; /* stock's cursor waits for the choice */
    changed = xpp_focal_qedit_refresh_slots(slot, 2u);
    for (i = 0; i < rows; ++i) {
        unsigned int raw = xpp_menu_current_visible_row(i);
        if (raw != ~0u && (unsigned int)table->rows[raw].key == xpp_focal_qedit.slot_key[slot]) {
            current = (int)i;
            break;
        }
    }
    if (!changed && xpp_focal_qedit.list_table == table && xpp_focal_qedit.list_rows == rows &&
        xpp_focal_qedit.list_cursor == cursor && xpp_focal_qedit.list_current == current)
        return 0;
    if (xpp_focal_qedit.list_table != table || xpp_focal_qedit.list_cursor != cursor)
        ++xpp_focal_qedit.list_serial;
    if (xpp_focal_qedit.list_table != table || xpp_focal_qedit.list_rows != rows || changed)
        ++xpp_focal_qedit.list_revision;
    xpp_focal_qedit.list_table = table;
    xpp_focal_qedit.list_rows = rows;
    xpp_focal_qedit.list_cursor = cursor;
    xpp_focal_qedit.list_current = current;
    xpp_focal_qedit_set_title(&xpp_focal_qedit.sheet_title, slot, table);
    xpp_focal_qedit.tabs = (unsigned int)xpp_focal_qedit_open_tabs();
    if (xpp_focal_qedit.tabs) xpp_focal_qedit_show_focus();
    return 1;
}

/* The session has no step queued, run through or given up: no more lists of a
 * swap are coming, and the list stock is on next must show. */
void FM_XppFocal_qEditSwapOver(void)
{
    xpp_focal_qedit.swapping = 0;
}

void FM_XppFocal_qEditReset(void)
{
    if (xpp_focal_qedit.tabs) Focalized_assignmentClose();
    memset(&xpp_focal_qedit, 0, sizeof xpp_focal_qedit);
}

unsigned int FM_XppFocal_qEditFocus(void)
{
    if (xpp_focal_qedit.mode >= 2u && xpp_focal_qedit.tabs) {
        const int choice = Focalized_assignmentShown(Focalized_assignmentFocus());
        return choice < 0 ? xpp_focal_qedit.list_cursor : (unsigned int)choice;
    }
    return xpp_focal_qedit.mode == 2u ? xpp_focal_qedit.list_cursor : xpp_focal_qedit.slot;
}

int FM_XppFocal_qEditNeedsCover(void)
{
    return xpp_focal_qedit.mode != 0u && xpp_focal_qedit.mode != 3u && !xpp_focal_qedit.covering;
}

/* Stock Q values use the tint atlas: the shared page's values, and the Q
 * editor's badges. */
int FM_XppFocal_qArtwork(unsigned int id)
{
    unsigned int tile;
    if ((id >> 24) != 0xffu) return 0;
    if (Focalized_qArtwork(id)) return 1;
    for (tile = 0; tile < XPP_FOCAL_Q_TILES; ++tile)
        if (xpp_focal_qedit.art[tile].id == id) return 1;
    return xpp_focal_qedit.tabs && xpp_focal_qedit.shown.id == id;
}

static void xpp_focal_qedit_slot_tapped(void *context, unsigned int index)
{
    (void)context;
#ifdef XPP_FOCAL_Q_SESSION
    if (FM_XppFocal_qSessionSlot(index)) return;
#endif
    if (xpp_focal_qedit.mode == 1u && index < XPP_FOCAL_Q_TILES)
        FM_XppFocal_tapQEditSlot(index);
}

static int xpp_focal_qedit_choice_row(const void *context, unsigned int index, struct Focal_Row *out)
{
    const struct menu_table *table = xpp_focal_qedit.list_table;
    unsigned int raw, key, word, s;
    char buf[FOCAL_TEXT_BYTES];
    (void)context;
    if (!table || !table->rows || !table->resources || !out ||
        xpp_menu_current_table() != table)
        return 0;
    raw = xpp_menu_current_visible_row(index);
    if (raw == ~0u) return 0;
    memset(out, 0, sizeof *out);
    key = (unsigned int)table->rows[raw].key;
    if (xpp_focal_qedit.mode == 3u) {
        const char *caption = FM_XppStock_choiceLabel(table, raw, buf);
        if (!caption) return 0;
        Focal_textSet(&out->label, caption);
    } else {
        word = table->resources[raw].words[XPP_FOCAL_Q_CAPTION_WORD];
        if (!word) word = table->resources[raw].words[XPP_FOCAL_Q_TITLE_WORD];
        if (!word || !FM_XppFocal_valueText(word, buf, sizeof buf)) return 0;
        Focal_textSet(&out->label, buf);
    }
    /* The chooser's leading icon: a caption pictogram or the row's own icon
     * (lib/menu's Q list word 4, a mod entry's icon). */
    FM_XppFocal_rowLeadingIcon(table, &table->resources[raw], key, out);
    out->disabled = (unsigned char)!xpp_menu_current_row_selectable(raw);
    if (xpp_focal_qedit.mode == 3u) {
        word = FM_XppStock_valueResource(table, key, XPP_FOCAL_MENU_CAPTION_WORD);
        if (word) {
            FM_XppFocal_recordRowIcon(word);
            out->icon_vector = word;
        }
    } else if (key != XPP_Q_CHOICE_NONE) {
        for (s = 0; s < XPP_FOCAL_Q_TILES; ++s)
            if (s != xpp_focal_qedit.slot && xpp_focal_qedit.slot_key[s] == key) {
                Focal_Grid_coordinate(out->value.utf8, &xpp_focal_q_grid, s);
                break;
            }
    }
    return 1;
}

static int xpp_focal_qedit_choice_allowed(const void *context, uint32_t index)
{
    (void)context;
    return xpp_focal_qedit.list_table && xpp_menu_current_table() == xpp_focal_qedit.list_table &&
        xpp_menu_visible_row_selectable((unsigned int)index);
}

static uint32_t xpp_focal_qedit_choice_revision(const void *context)
{
    (void)context;
    return (xpp_focal_qedit.slot << 16) ^ xpp_focal_qedit.list_revision;
}

static void xpp_focal_qedit_choice_chosen(void *context, unsigned int index)
{
    (void)context;
#ifdef XPP_FOCAL_Q_SESSION
    if (FM_XppFocal_qSessionChoose(index)) return;
#endif
    FM_XppFocal_tapOption(index);
}

static void xpp_focal_qedit_choice_dismissed(void *context)
{
    (void)context;
#ifdef XPP_FOCAL_Q_SESSION
    if (FM_XppFocal_qSessionDismiss()) return;
#endif
    FM_XppFocal_tapBack();
}

/* ---- The function list with tabs ---------------------------------------- */

static uint32_t xpp_focal_qedit_tab_key(const void *context, unsigned int choice)
{
    const struct menu_table *table = xpp_focal_qedit.list_table;
    const unsigned int raw = table ? xpp_menu_current_visible_row(choice) : ~0u;
    (void)context;
    return raw == ~0u ? ~0u : (unsigned int)table->rows[raw].key;
}
static int xpp_focal_qedit_tab_allowed(const void *context, unsigned int choice) { return xpp_focal_qedit_choice_allowed(context, choice); }
static void xpp_focal_qedit_tab_slot(const void *context, unsigned int slot, struct Focal_Text *out)
{
    (void)context;
    memset(out, 0, sizeof *out);
    Focal_Grid_coordinate(out->utf8, &xpp_focal_q_grid, slot);
}

/* Static: this file is linked where no vector code may be (mod.json). */
static struct Focalized_AssignmentSource xpp_focal_qedit_source = {
    .key = xpp_focal_qedit_tab_key, .row = xpp_focal_qedit_choice_row,
    .allowed = xpp_focal_qedit_tab_allowed, .slot_name = xpp_focal_qedit_tab_slot,
    .revision = xpp_focal_qedit_choice_revision,
};

static int xpp_focal_qedit_open_tabs(void)
{
#ifdef XPP_FOCAL_Q_SESSION
    /* A swap runs through both slots' lists, which only the page's own editor can. */
    xpp_focal_qedit_source.swaps = (unsigned char)FM_XppFocal_qSessionEditing();
#endif
    uint32_t held[XPP_FOCAL_Q_TILES];
    for (unsigned int slot = 0; slot < XPP_FOCAL_Q_TILES; ++slot) held[slot] = xpp_focal_qedit.slot_key[slot];
    return Focalized_assignmentOpen(1, &xpp_focal_qedit_source, xpp_focal_qedit.list_rows, held,
                                    XPP_FOCAL_Q_TILES, xpp_focal_qedit.slot);
}

/* The tile and the title behind the sheet show the function in focus. */
static void xpp_focal_qedit_show_focus(void)
{
    if (xpp_focal_qedit.mode == 3u) return;     /* no tile behind it */
    const struct menu_table *items = &quick_menu_item_table;
    const int choice = Focalized_assignmentShown(Focalized_assignmentFocus());
    const unsigned int key = choice < 0 ? ~0u : xpp_focal_qedit_tab_key(0, (unsigned int)choice);
    const int row = xpp_focal_qedit_find_row(items, key);
    const unsigned int badge = row < 0 ? 0u : items->resources[row].words[XPP_FOCAL_Q_ASSIGN_BADGE_WORD];
    if (badge != xpp_focal_qedit.shown.id) {
        memset(&xpp_focal_qedit.shown, 0, sizeof xpp_focal_qedit.shown);
        if ((badge >> 24) == 0xffu && xpp_focal_q_art_drawable(badge)) {
            xpp_focal_qedit.shown.id = badge;
            xpp_focal_q_art_measure(&xpp_focal_qedit.shown);
        }
    }
    xpp_focal_qedit_title_of(&xpp_focal_qedit.shown_title, xpp_focal_qedit.slot, items, row);
}

/* A key of the tabbed list: a step (row or tab), or with `choose` its OK.
 * 0 when the list has no tabs. */
int FM_XppFocal_qEditTabKey(int step, int turn, int choose)
{
    if (xpp_focal_qedit.mode < 2u || !xpp_focal_qedit.tabs) return 0;
    if (step) Focalized_assignmentStep(step);
    if (turn) Focalized_assignmentTurn(turn);
    if (step || turn) xpp_focal_qedit_show_focus();
    if (choose && Focalized_assignmentAllowed(Focalized_assignmentFocus()))
        xpp_focal_qedit_tabs_chosen(0, Focalized_assignmentFocus());
    return 1;
}

static void xpp_focal_qedit_tabs_chosen(void *context, unsigned int row)
{
    unsigned int index;
    const unsigned int kind = Focalized_assignmentPick(row, &index);
    if (kind == FOCALIZED_ASSIGNMENT_CHOICE) {
        Focalized_assignmentTook(index);
        /* Stock applies what its cursor passes: put it next to the choice. */
        (void)xpp_menu_focus_beside(index);
        xpp_focal_qedit_choice_chosen(context, index);
    }
#ifdef XPP_FOCAL_Q_SESSION
    else if (kind == FOCALIZED_ASSIGNMENT_SWAP) {
        const int theirs = Focalized_assignmentChoiceOf(xpp_focal_qedit.slot_key[index]);
        const int ours = Focalized_assignmentChoiceOf(xpp_focal_qedit.slot_key[xpp_focal_qedit.slot]);
        if (theirs < 0 || ours < 0) return;
        xpp_focal_qedit.swapping = 2u;
        if (!FM_XppFocal_qSessionSwap((unsigned int)theirs, index, (unsigned int)ours, xpp_focal_qedit.slot))
            xpp_focal_qedit.swapping = 0;
    }
#endif
}

static const struct Focalized_QAssignmentViewDelegate xpp_focal_qedit_tabs_delegate = {
    .choice_chosen = xpp_focal_qedit_tabs_chosen,
    .choice_dismissed = xpp_focal_qedit_choice_dismissed,
};

static const struct Focalized_QAssignmentViewDelegate xpp_focal_qedit_delegate = {
    .slot_tapped = xpp_focal_qedit_slot_tapped,
    .choice_chosen = xpp_focal_qedit_choice_chosen,
    .choice_dismissed = xpp_focal_qedit_choice_dismissed,
};

/* ---- A held Fn button's function list ----------------------------------- */

/* Stock opens the list over the shooting screen and applies what its cursor
 * is on; BACK there puts the function back. The page shows FUNCTION (Fn)
 * SETTING's sheet over the live image instead, and hands the choice to stock's
 * cursor and OK, as the Q editor's list does. */
int FM_XppFocal_fnListTable(const void *opaque, unsigned int key)
{
    const struct menu_table *table = opaque;
    return Focalized_fnListSlot && table && table->id == key && table->rows && table->resources &&
        Focalized_fnListSlot(table) >= 0;
}

int FM_XppFocal_fnListSync(const void *opaque, unsigned int rows)
{
    const int slot = Focalized_fnListSlot(opaque);
    if (slot < 0) return -1;
    if (xpp_focal_qedit.mode == 3u && xpp_focal_qedit.list_table == opaque &&
        xpp_focal_qedit.list_rows == rows && xpp_focal_qedit.slot == (unsigned int)slot)
        return 0; /* stock's cursor waits for the choice */
    FM_XppFocal_qEditReset();
    xpp_focal_qedit.list_table = opaque;
    xpp_focal_qedit.list_rows = rows;
    xpp_focal_qedit.slot = (unsigned int)slot;
    if (!Focalized_fnHeldOpen(&xpp_focal_qedit_source, rows, (unsigned int)slot)) {
        FM_XppFocal_qEditReset();
        return -1;
    }
    xpp_focal_qedit.tabs = 1;
    xpp_focal_qedit.mode = 3u;
    return 1;
}

void FM_XppFocal_qEditScreen(void)
{
    struct Focalized_QAssignmentView *view = &xpp_focal_qedit_view;
    unsigned int slot;
    if (xpp_focal_qedit.mode == 3u) {
        Focalized_fnHeldScreen(xpp_focal_qedit.slot, xpp_focal_qedit_tabs_chosen,
                               xpp_focal_qedit_choice_dismissed, !FM_XppFocal_tapDismissing());
        return;
    }
    memset(view, 0, sizeof *view);
    view->page = CLAY_ID("focalized-xt20-qedit");
    view->grid = &xpp_focal_qedit_grid;
    view->title = xpp_focal_qedit.title;
    memcpy(view->hints, Focalized_QAssignmentSlotHints, sizeof view->hints);
    view->hint_count = 2;
    view->focused = xpp_focal_qedit.slot;
    view->delegate = &xpp_focal_qedit_delegate;
    /* Stock keeps every key, the cursor and the staged values: the page
     * follows them and hands taps back to stock's own paths. */
    view->owns_input = 0;
    view->draws_slots = 1;
    view->stripe = 1;
    for (slot = 0; slot < XPP_FOCAL_Q_TILES; ++slot) {
        /* Stock paints its badge canvases only under its own window. */
        view->slots[slot].art = xpp_focal_qedit.covering ? &xpp_focal_qedit.art[slot] : 0;
        view->slots[slot].caption = xpp_focal_qedit.slot_text[slot];
        view->slots[slot].enabled = 1;
    }
    if (xpp_focal_qedit.mode == 2u && xpp_focal_qedit.list_rows) {
        view->choices.title = xpp_focal_qedit.sheet_title;
        memcpy(view->choices.hints, Focalized_QAssignmentChoiceHints, sizeof Focalized_QAssignmentChoiceHints);
        view->choices.hint_count = 2;
        view->choices.tile = xpp_focal_qedit.slot;
        view->choices.count = xpp_focal_qedit.list_rows;
        view->choices.current = xpp_focal_qedit.list_current;
        view->choices.focused = xpp_focal_qedit.list_cursor;
        view->choices.serial = xpp_focal_qedit.list_serial;
        view->choices.presented = !FM_XppFocal_tapDismissing();
        view->choices.rows.row = xpp_focal_qedit_choice_row;
        view->choices.rows.allowed = xpp_focal_qedit_choice_allowed;
        view->choices.rows.revision = xpp_focal_qedit_choice_revision;
        view->choices.rows_context = &xpp_focal_qedit;
        if (xpp_focal_qedit.tabs) {
            static uint32_t shown_serial;
            /* A tap on a tab moves the focus too. */
            if (shown_serial != Focalized_assignmentSerial()) xpp_focal_qedit_show_focus();
            shown_serial = Focalized_assignmentSerial();
            view->delegate = &xpp_focal_qedit_tabs_delegate;
            view->title = xpp_focal_qedit.shown_title;
            if (xpp_focal_qedit.shown.id) view->slots[xpp_focal_qedit.slot].art = &xpp_focal_qedit.shown;
            Focalized_assignmentChoices(&view->choices);
        }
    }
    Focalized_QAssignmentDrawPage(view);
}
