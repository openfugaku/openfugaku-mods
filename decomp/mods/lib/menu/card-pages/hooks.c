#include "x70mod.h"
#include "api.h"
#include "x70_menu.h"
#include "../cards.h"
#include "fm_event_rows.h"

int x70_menu_report_destination(void);
unsigned int x70_menu_card_arrow(const void *request);
int x70_menu_card_summary(int index, void *summary);
const unsigned int x70_menu_card_backend = 1;
/* Presentation's absolute root-index switch is proven independently in both
 * complete caller bodies (mod_card_selection); earlier eligibility reads and
 * the one-based switch keep the mod node's real index. */
FM_HOOK_CALL(ui_handle_menu_execution_event, ui_menu_get_report_field_04, 29, x70_menu_cards_select_index);
/* Stock SOUND SET-UP scene, with mod-only generic card draw dispatch. */
FM_HOOK_WORD_AT(FM_EVENT_DRAW_SLOT_SOURCE(0x188), FM_EVENT_DRAW_SLOT(X70_MENU_CARD_SCREEN),
              x70_menu_cards_draw, overlay_dispatch_category_2e, FM_PHASE_OVERLAYS);
FM_HOOK_CALL(ui_menu_collect_current_report, ui_menu_classify_report_destination, 1, x70_menu_report_destination);
FM_HOOK_CALL(ui_menu_snapshot_current_report, ui_menu_classify_report_destination, 1, x70_menu_snapshot_report_destination, FM_PHASE_MAIN);
FM_HOOK_CALL(overlay_draw_selection_panel, overlay_alternate_choice_is_enabled, 1, x70_menu_card_arrow);
FM_HOOK_CALL(overlay_draw_menu_tree, menu_tree_summarize_node, 1, x70_menu_card_summary);
/* Native word-0 card values and the foreground native caption pass. */
FM_HOOK_CALL(overlay_draw_menu_tree, ui_menu_read_child_record_word, 1, x70_menu_cards_value_resource);
FM_HOOK_CALL(overlay_draw_menu_tree, overlay_draw_selection_caption, 1, x70_menu_cards_value_caption);
/* The selection tree (SHOOTING MENU and other tabbed lists): a page opener's
 * own value in the row's value (1), selected preview (2) and selected value
 * (3) lookups, instead of its first page row's label. */
FM_HOOK_CALL(overlay_draw_selection_tree, ui_menu_read_child_record_word, 1, x70_menu_list_value_resource);
FM_HOOK_CALL(overlay_draw_selection_tree, ui_menu_read_child_record_word, 2, x70_menu_list_value_resource);
FM_HOOK_CALL(overlay_draw_selection_tree, ui_menu_read_child_record_word, 3, x70_menu_list_value_resource);

FM_HOOK_CALL(overlay_draw_grid_title, overlay_draw_grid_resource, 1, x70_menu_cards_stock_title);
