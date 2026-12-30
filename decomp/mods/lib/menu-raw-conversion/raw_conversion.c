/* lib/menu binding: playback RAW CONVERSION (ui_raw_conversion_node; X70
 * 12 stock rows, X-E2S 13). */
#include "x70mod.h"
#include "fm_event.h"
#include "api.h"
#include "x70mod.h"
#include "x70_menu.h"
#include "menu_raw_conversion_target.h"
#include "ui/record/record_playback_transition_state.h"

extern struct x70_menu_node ui_raw_conversion_node;
extern const struct x70_menu_child ui_raw_conversion_children[];
extern const struct x70_menu_record ui_raw_conversion_records[];

/* Added rows: film-grain, clarity, monochromatic-color's two and smooth-skin. */
#define RAW_CONVERSION_EXTRA 5

/* playback_view_select_route sets the view step to 3 when it opens one of
 * stock's pickers; MENU/OK then applies and returns to the list (step 2).
 * lib/menu opens its own pickers, so set the step as stock would; otherwise
 * the picker's close leaves the list's state and the menu takes no input. */
#define PICKER_OPEN_STEP 3
/* The step's offset is the body's located RAW_CONVERSION_PICKER_STEP (X70 +0x108,
 * X100T +0x11a, X20 +0x120): the generated header. */
static void picker_opened(const struct x70_menu_item *item)
{
    (void)item;
    *(volatile unsigned short *)((char *)&record_transition_state + RAW_CONVERSION_VIEW_STEP_OFFSET) =
        PICKER_OPEN_STEP;
}
X70_SHARED struct x70_menu_child x70_menu_raw_conversion_children[RAW_CONVERSION_ROWS + RAW_CONVERSION_EXTRA + 1] = X70_MENU_EMPTY_CHILDREN;
X70_SHARED struct x70_menu_record x70_menu_raw_conversion_records[RAW_CONVERSION_ROWS + RAW_CONVERSION_EXTRA];
X70_SHARED const struct x70_menu_item *x70_menu_raw_conversion_items[RAW_CONVERSION_EXTRA];
/* RAW CONVERSION shows only in playback (UI mode 4). */
X70_SHARED struct x70_menu_binding x70_menu_raw_conversion = {
    .node = &ui_raw_conversion_node, .stock_children = ui_raw_conversion_children,
    .stock_records = ui_raw_conversion_records, .stock_rows = RAW_CONVERSION_ROWS,
    .children = x70_menu_raw_conversion_children, .records = x70_menu_raw_conversion_records,
    .ui_modes = 1u << 4, .capacity = RAW_CONVERSION_EXTRA, .items = x70_menu_raw_conversion_items,
    .picker_opened = picker_opened, .no_row_values = 1, .plain_labels = 1,
};
X70_MENU_BINDING_CHECKED(x70_menu_raw_conversion);

/* The node words point at these lists from power-on; until the late bind
 * they hold the stock rows and the end row. */
static void stock_rows(void)
{
    unsigned int i;
    for (i = 0; i < RAW_CONVERSION_ROWS; ++i) {
        x70_menu_raw_conversion_children[i] = ui_raw_conversion_children[i];
        x70_menu_raw_conversion_records[i] = ui_raw_conversion_records[i];
    }
    x70_menu_raw_conversion_children[RAW_CONVERSION_ROWS].key = X70_MENU_CHILD_END_KEY;
    x70_menu_raw_conversion_children[RAW_CONVERSION_ROWS].node = 0;
}
FM_ON(FM_BootSettings, stock_rows);

/* Overlays: binding resolves row text through overlay resource functions. Mod
 * choices open as pickers, on FILM SIMULATION's page. */
#define FILM_SIMULATION_KEY 2
static void bind(void)
{
    unsigned int i;
    for (i = 0; i < RAW_CONVERSION_ROWS; ++i)
        if (ui_raw_conversion_children[i].key == FILM_SIMULATION_KEY)
            x70_menu_raw_conversion.choice_template = ui_raw_conversion_children[i].node;
    x70_menu_bind(&x70_menu_raw_conversion);
}
FM_ON(FM_BootScreenOn, bind);
X70_MENU_NODE_WORD(ui_raw_conversion_node, 0x18, x70_menu_raw_conversion_children, ui_raw_conversion_children, FM_PHASE_STARTUP);
X70_MENU_NODE_WORD(ui_raw_conversion_node, 0x1c, x70_menu_raw_conversion_records, ui_raw_conversion_records, FM_PHASE_MAIN);
