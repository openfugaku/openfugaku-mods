/* X70 1.10: what FUNCTION (Fn) SETTING's shared page draws for this body.
 *
 * X70 1.10's Fn overview (overlay_draw_normalized_panel_item_2b, 0x019ee5e0)
 * reaches selection panel 0x2a, whose overlay_draw_alternate_query draws
 * stock's 420x408 body, the leaders while the cross keys are Fn buttons, and
 * the focused button's marker, at OSD grid (3,3). The body is LCD x 45, just
 * below the title. Stock lists the buttons from y 72 in 48-pixel rows, so each
 * leader meets its button's row.
 *
 * Which body art the page shows comes from gen_fn_diagram.py for the selected
 * firmware: stock's own art and markers, our drawing of the body with each
 * button's box, or no diagram. Stock's 0xff00038d is the X70 in every one of
 * these firmwares, so only the X70 shows it. */
#include "resources.h"
#include "fn_diagram.h"
#include "rows_x70_110.h"
#include "fn_setting.h"
#include "MenuStack.h"
#include "focal_components.h"
#include "fm_menu_declare.h"
#include "fm_stock_menu_native.h"
#include "x70_menu.h"
#include "x70_stock_menu.h"
#include "x70_action_resources.h"
#include "api.h"
#include "ui/menus/overlay_time_status.h"
#include "target_facts.generated.h"
#include <stdint.h>

#define FN_DIAGRAM_X 45
#define FN_DIAGRAM_WIDTH 473
#define FN_DIAGRAM_HEIGHT 408
#define FN_ROWS_TOP 72

/* Stock's title for Fn button `slot`: overlay_palette_choice_label names
 * the title of the button whose place is this byte. Its offset differs by
 * firmware (X70 0xd1c0, X-E2 and X-E2S 0xc0f0); with the X70's on the X-E2,
 * every button's sheet was titled "Fn1 BUTTON SETTING". */
static unsigned int title_resource(unsigned int slot)
{
    volatile unsigned char *choice =
        (unsigned char *)ov48u_format_state + FOCALIZED_FN_TITLE_CHOICE_OFFSET;
    unsigned char saved = *choice;
    *choice = (unsigned char)slot;
    unsigned int title = overlay_palette_choice_label();
    *choice = saved;
    return title;
}

#if FOCALIZED_FN_DIAGRAM_STOCK
extern const unsigned int ui_fn_diagram_markers[];

/* The leaders show while the cross keys are Fn buttons. */
static int fn_leaders_drawn(void)
{
    return ui_setting_get_current_profile_value_forward(
        Focalized_fnSettings_x70_110[FOCALIZED_FN_CROSSKEY], 0) == 1;
}

static const struct Focalized_FnDiagram fn_diagram = {
    .artwork = FOCALIZED_VECTOR_FN_BUTTONS,
    .leaders = FOCALIZED_VECTOR_FN_LEADERS,
    .markers = ui_fn_diagram_markers,
    .marker_count = 8,
    .left = FN_DIAGRAM_X,
    .width = FN_DIAGRAM_WIDTH,
    .height = FN_DIAGRAM_HEIGHT,
    .rows_top = FN_ROWS_TOP,
    .leaders_drawn = fn_leaders_drawn,
};
#elif FOCALIZED_FN_DIAGRAM_DRAWN
/* The focused row's button, filled in the cursor color over the drawing,
 * inside the button's own shape. */
static int fn_marker_box(unsigned int slot, struct Focalized_FnMarker *out)
{
    if (slot >= FOCALIZED_FN_DIAGRAM_BUTTONS) return 0;
    out->x = (short)focalized_fn_marks[slot].x;
    out->y = (short)focalized_fn_marks[slot].y;
    out->w = (short)focalized_fn_marks[slot].width;
    out->h = (short)focalized_fn_marks[slot].height;
    out->color = Focal_theme()->shift_grid.cursor;
    out->spans = &focalized_fn_spans[focalized_fn_marks[slot].first];
    out->span_count = focalized_fn_marks[slot].count;
    return 1;
}

static const struct Focalized_FnDiagram fn_diagram = {
    .artwork = X70_RESOURCE_ID(focalized_fn_body),
    .left = FN_DIAGRAM_X,
    .width = FN_DIAGRAM_WIDTH,
    .height = FN_DIAGRAM_HEIGHT,
    .rows_top = FN_ROWS_TOP,
    .marker_box = fn_marker_box,
    /* Stock's X70 leader: 1 px gray, level with the row until just past the
     * body, then straight to the button. */
    .leader = 1,
    .leader_color = {155, 155, 155, 255},
    .leader_width = 1.0f,
    .leader_bend = FOCALIZED_FN_LEADER_BEND,
};
#endif

const struct Focalized_FnDiagram *Focalized_fnDiagram(void)
{
#if FOCALIZED_FN_DIAGRAM_STOCK || FOCALIZED_FN_DIAGRAM_DRAWN
    return &fn_diagram;
#else
    return 0;
#endif
}

static const struct Focal_FooterHint fn_hints[] = {
    {FOCAL_FOOTER_GLYPH_CONFIRM, FOCALIZED_RESOURCE_SET_CANCEL_HINTS, 0},
    {FOCAL_FOOTER_GLYPH_CANCEL, FOCALIZED_RESOURCE_SET_CANCEL_HINTS, 0},
};

const struct Focal_FooterHint *Focalized_fnHints(void)
{
    return fn_hints;
}

/* The button whose assignment this is: its place among the Fn buttons. */
static unsigned int fn_slot(FM_MenuId id)
{
    const struct x70_menu_node *parent = 0;
    unsigned int raw = 0;
    if (!FM_StockMenu_nativeRow(id, &parent, &raw) ||
        parent != (const struct x70_menu_node *)ui_qfn_fn_buttons_node) return 0;
    return raw;
}

unsigned int Focalized_fnSlotTitle(FM_MenuId id)
{
    return title_resource(fn_slot(id));
}

int Focalized_fnButtonsPage_x70_110(const struct x70_menu_node *node)
{
    return node == (const struct x70_menu_node *)ui_qfn_fn_buttons_node;
}
