/* Stock's own menu numbers its tabs by page. Leaving page 6 of the shooting
 * menu with LEFT asked for the sixth tab, which stock does not have, and
 * landed on the first; the strip highlighted no tab while page 6 showed.
 * With the strip focused, stock shows the page numbered like the tab, so page
 * 6 turned into page 5. */
#include "x70mod.h"
#include "ui/core/ui_core_frame_state.h"
#include "ui/menus/overlay_time_status.h"
#include "ui/menus/selection_tree_draw.h"
#include "pages.h"

/* The row style is a descriptor pointer that this tree always passes as zero. */
extern void overlay_choose_descriptor_palette(unsigned int selected, unsigned int state, unsigned int style);

int ui_menu_collect_current_report(struct state_info *report);

enum { SHORT_MENU_MODE = 0x2c, STRIP_ROOT = 0 };

/* The menu and page LEFT last came from. */
static struct { int root, page; } left_from;

static int short_menu(void)
{
    return g_00c9aafc && g_00c9aafc->value_0 == SHORT_MENU_MODE;
}

int menu_cursor_key_at_page(int page)
{
    const struct tree_node *node = menu_cursor.node_0;
    const int row = FM_StockTabStrip_firstRow(menu_cursor.flags_20, menu_cursor.rows_18, node->value_c, page);
    if (row < 0) return 0;
    if (node->index_0 == STRIP_ROOT && node->children_18[row].node) {
        left_from.root = node->children_18[row].node->index_0;
        left_from.page = page;
    }
    return node->children_18[row].key;
}
FM_OVERRIDE(menu_cursor_key_at_page);

/* The palette of each row stock draws. Stock works out the page again on every
 * draw, has read it for the rows by now, and reads it after this only for the
 * strip. */
void FM_StockTabStrip_rowPalette(unsigned int selected, unsigned int state, unsigned int style)
{
    overlay_choose_descriptor_palette(selected, state, style);
    ov48u_tree_items.page = (unsigned char)FM_StockTabStrip_tab(
        ov48u_tree_items.root, short_menu(), ov48u_tree_items.page);
}
FM_HOOK_CALL(overlay_draw_selection_tree, overlay_choose_descriptor_palette, 1, FM_StockTabStrip_rowPalette);

/* Stock draws the list beside the strip from this report, and RIGHT returns to
 * the selected row when the report names its page. Stock's availability checks
 * read the report: asking for a row's state here would never return. */
static int report_strip_page(struct state_info *report)
{
    const int result = FM_STOCK(ui_menu_collect_current_report)(report);
    const struct tree_node *strip = menu_cursor.node_0, *menu;
    unsigned int page, shown;

    if (!report || !strip || strip->index_0 != STRIP_ROOT || !strip->children_18 ||
        menu_cursor.start_8 >= menu_cursor.rows_18) return result;
    menu = strip->children_18[menu_cursor.start_8].node;
    if (!menu || menu->index_0 != left_from.root) return result;
    page = (unsigned int)report->reserved_1c;
    shown = FM_StockTabStrip_shownPage((unsigned int)menu->index_0, short_menu(), page, (unsigned int)left_from.page);
    report->reserved_1c = (int)shown;
    report->reserved_24 += (int)(shown - page);
    return result;
}
FM_HOOK_ENTRY(ui_menu_collect_current_report, report_strip_page, FM_PHASE_MAIN);
