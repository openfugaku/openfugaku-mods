/* X-T20 2.11: FUNCTION (Fn) SETTING on the shared page.
 *
 * SET UP > BUTTON/DIAL SETTING > FUNCTION (Fn) SETTING (stock menu table 348)
 * draws its own camera body beside the eight buttons, marks the focused
 * button's control with a small green box, and leads from that button's row to
 * the box. This supplies the shared page (fn_setting.c) with that artwork, its
 * placement, the eight marker boxes and the leader, and names the buttons'
 * rows and their assignment sheet. */
#include "../fn_setting.h"
#include "xpp_focal_menu.h"
#include "xpp_menu_lists.h"
#include "x70_action_resources.h"
#include <stdint.h>
#ifdef XPP_FN_DELETE_MARKER
#include "fm_action_declare.h"
#include "fm_menu_declare.h"
#include "fm_menu_declarations.h"
#include "fm_menu_revision.h"
#include "dial_page.h"

/* A card without the controls mod lists stock's buttons only. */
#pragma weak Controls_dialBody
#pragma weak Controls_dialAction
#pragma weak Controls_dialChoices
#pragma weak Controls_dialActionName
#pragma weak Controls_dialActionGlyph
#pragma weak Controls_dialAssign
#endif

/* The page opened by the row `id`: its child is the Fn button list. */
int FM_XppFocal_fnButtonsPage(FM_MenuId id)
{
    const struct menu_table *table, *child;
    unsigned int raw;
    if (!FM_XppMenu_sectionRowOf(id, 0, &table, &raw) || !table ||
        raw >= FM_XppStock_tableRows(table))
        return 0;
    child = (const struct menu_table *)table->rows[raw].child;
    return child && child->id == XPP_FN_BUTTON_TABLE;
}

/* One of the eight buttons: a row of the Fn button list. */
int FM_XppFocal_fnButtonRow(FM_MenuId id)
{
    const struct menu_table *table;
    unsigned int raw;
    return FM_XppMenu_sectionRowOf(id, 0, &table, &raw) && table &&
        table->id == XPP_FN_BUTTON_TABLE;
}

/* ---- DELETE, after stock's eight ----------------------------------------- */

#ifdef XPP_FN_DELETE_MARKER
/* Stock gives this button no function while shooting and has no place for one:
 * the controls mod keeps it with the dials', and an unassigned one stays
 * stock's. */
static int xpp_focal_delete_place(void)
{
    return Controls_dialBody.delete_place;
}

static int xpp_focal_delete_read(uint32_t item)
{
    (void)item;
    return Controls_dialAction(xpp_focal_delete_place());
}

static enum FM_Result xpp_focal_delete_write(uint32_t item, int action)
{
    (void)item;
    Controls_dialAssign(xpp_focal_delete_place(), action);
    return Controls_dialAction(xpp_focal_delete_place()) == action ? FM_Result_DONE : FM_Result_REJECTED;
}

/* The list's functions. Finding them searches every menu row for each mod
 * function, and the sheet reads each option several times a frame, so they are
 * found again only when the menu changed. */
static unsigned int xpp_focal_delete_choices(const unsigned char **actions)
{
    static unsigned char found[CONTROLS_DIAL_CHOICES], count;
    static uint32_t revision;
    if (!count || revision != FM_Menu_revision()) {
        revision = FM_Menu_revision();
        count = (unsigned char)Controls_dialChoices(xpp_focal_delete_place(), found);
    }
    *actions = found;
    return count;
}

static int xpp_focal_delete_count(uint32_t item)
{
    const unsigned char *actions;
    (void)item;
    return (int)xpp_focal_delete_choices(&actions);
}

static void xpp_focal_delete_option(uint32_t item, int index, struct FM_ActionOption *out)
{
    const unsigned char *actions;
    const char *name;
    unsigned int length = 0;
    (void)item;
    if ((unsigned int)index >= xpp_focal_delete_choices(&actions)) return;
    const int action = actions[index];
    const unsigned short glyph = Controls_dialActionGlyph(action);
    out->key = (uint32_t)action;
    out->allowed = 1;
    name = action ? Controls_dialActionName(xpp_focal_delete_place(), action) : "NONE";
    for (; name[length] && length + 1u < sizeof out->caption.utf8; ++length)
        out->caption.utf8[length] = name[length];
    out->caption.utf8[length] = 0;
    if (glyph) out->artwork = (struct FM_Icon){FM_IconKind_GLYPH, glyph};
}

_Static_assert(CONTROLS_DIAL_CHOICES == 64, "the declaration below takes a number");
FM_ACTION(focal_fn_delete, .label = "DELETE", .read = xpp_focal_delete_read, .write = xpp_focal_delete_write,
          .count = xpp_focal_delete_count, .option = xpp_focal_delete_option,
          .option_limit = 64);
FM_MENU(focal_fn_delete, VALUE(focal_fn_delete, ITEM_VIEW(MenuFnButtonRow), DETAIL_VIEW(MenuFnAssignment)),
        INTERFACE);
#endif

FM_MenuId FM_XppMenu_addedRow(FM_MenuId page, unsigned int index)
{
#ifdef XPP_FN_DELETE_MARKER
    if (!index && Controls_dialAction && FM_XppFocal_fnButtonsPage(page)) return FM_Id_make(FM_MENU_focal_fn_delete, 0);
#else
    (void)page;
    (void)index;
#endif
    return FM_MENU_NONE;
}

static int xpp_focal_fn_record(FM_MenuId id, const struct menu_table **table, unsigned int *raw)
{
    return FM_XppMenu_sectionRowOf(id, 0, table, raw) && *table &&
        (*table)->id == XPP_FN_BUTTON_TABLE && *raw < FM_XppStock_tableRows(*table);
}

static const struct {
    short x, y, w, h;
} xpp_focal_fn_markers[] = {
    XPP_FN_MARKERS,
#ifdef XPP_FN_DELETE_MARKER
    XPP_FN_DELETE_MARKER,
#endif
};

static int xpp_focal_fn_marker_box(unsigned int slot, struct Focalized_FnMarker *out)
{
    if (slot >= sizeof xpp_focal_fn_markers / sizeof xpp_focal_fn_markers[0]) return 0;
    out->x = xpp_focal_fn_markers[slot].x;
    out->y = xpp_focal_fn_markers[slot].y;
    out->w = xpp_focal_fn_markers[slot].w;
    out->h = xpp_focal_fn_markers[slot].h;
    out->spans = 0;
    out->span_count = 0;
    out->color = (Clay_Color){XPP_FN_MARKER_RED, XPP_FN_MARKER_GREEN,
                              XPP_FN_MARKER_BLUE, 255};
    return 1;
}

static const struct Focalized_FnDiagram xpp_focal_fn_diagram = {
    .artwork = XPP_FN_DIAGRAM_ARTWORK,
    .leaders = 0,
    .markers = 0,
    .marker_count = 0,
    .left = XPP_FN_DIAGRAM_LEFT,
    .top = XPP_FN_DIAGRAM_TOP,
    .width = XPP_FN_DIAGRAM_WIDTH,
    .height = XPP_FN_DIAGRAM_HEIGHT,
    .rows_top = XPP_FN_ROWS_TOP,
#ifdef XPP_FN_DELETE_MARKER
    .row_pitch = (480u - XPP_FN_ROWS_TOP) / (sizeof xpp_focal_fn_markers / sizeof xpp_focal_fn_markers[0]),
#endif
    .leaders_drawn = 0,
    .marker_box = xpp_focal_fn_marker_box,
    .leader = 1,
    .leader_color = {255, 255, 255, 255},
    .leader_width = 2.0f,
};

const struct Focalized_FnDiagram *Focalized_fnDiagram(void)
{
    return &xpp_focal_fn_diagram;
}

/* The button's own name ("Fn1", "AE-L", "R-DIAL"). */
unsigned int Focalized_fnSlotTitle(FM_MenuId id)
{
    const struct menu_table *table;
    unsigned int raw;
    if (!xpp_focal_fn_record(id, &table, &raw)) return 0;
    return FM_XppStock_rowCaptionResource(table, raw);
}

/* ---- The buttons as the sheet's slots ----------------------------------- */

#ifdef XPP_FN_ASSIGNMENT_PLACES
extern int FM_XppFocal_menuCommitValue(unsigned int property, unsigned int key);

static const struct menu_table *xpp_focal_fn_table;

int Focalized_fnSlot(FM_MenuId id)
{
    unsigned int raw;
    return xpp_focal_fn_record(id, &xpp_focal_fn_table, &raw) ? (int)raw : -1;
}

unsigned int Focalized_fnSlots(void)
{
    return xpp_focal_fn_table ? FM_XppStock_tableRows(xpp_focal_fn_table) : 0u;
}

uint32_t Focalized_fnHeld(unsigned int slot)
{
    return FM_XppStock_settingKey(XPP_FN_PROPERTY + slot);
}

void Focalized_fnSlotName(unsigned int slot, struct Focal_Text *out)
{
    const unsigned int title = xpp_focal_fn_table ? FM_XppStock_rowCaptionResource(xpp_focal_fn_table, slot) : 0u;
    Focal_textSet(out, title ? x70_action_resource_caption(title, 0) : "");
}

int Focalized_fnListSlot(const void *opaque)
{
    extern unsigned int fn_index_property(unsigned int index);
    const struct menu_table *list = opaque, *buttons;
    if (!list || list->id != XPP_FN_CHOOSER_TABLE) return -1;
    buttons = (const struct menu_table *)list->parent;
    if (!buttons || buttons->id != XPP_FN_BUTTON_TABLE) return -1;
    xpp_focal_fn_table = buttons;
    const unsigned int slot = fn_index_property(*XPP_UI_INFO_FN_INDEX) - XPP_FN_PROPERTY;
    return slot < Focalized_fnSlots() ? (int)slot : -1;
}

int Focalized_fnAssign(unsigned int slot, uint32_t key)
{
    return slot < Focalized_fnSlots() && FM_XppFocal_menuCommitValue(XPP_FN_PROPERTY + slot, key);
}
#endif
