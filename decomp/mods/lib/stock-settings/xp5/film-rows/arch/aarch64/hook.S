#include "x70mod.h"
#include "stock_settings_xp5_film_rows_target.generated.h"

.text
.balign 4

/* Each site is one bl to stock's row availability test. The thunk makes that
 * call through a hook, which calls the stock test itself, and resumes after
 * the replaced word. The call clobbers x30 as the stock call does, and every
 * site keeps its live values in callee-saved registers or on the stack. The
 * offsets are the X-E5 1.12's and the X-S20 3.30's; each body states the `bl`
 * word at every site, which differs with the distance to the test. */
fm_hook_insn menu_rebuild_visible_rows + 0xe0, FM_StockSettingsXp5FilmRows_thunk, STOCK_SETTINGS_XP5_FILM_ROWS_FILM_ROW_REBUILD_WORD
FM_StockSettingsXp5FilmRows_thunk:
    bl FM_StockSettingsXp5FilmRows_row
    b menu_rebuild_visible_rows + 0xe4

fm_hook_insn menu_row_descriptor_get + 0x90, FM_StockSettingsXp5FilmRows_describeThunk, STOCK_SETTINGS_XP5_FILM_ROWS_FILM_ROW_DESCRIBE_WORD
FM_StockSettingsXp5FilmRows_describeThunk:
    bl FM_StockSettingsXp5FilmRows_describe
    b menu_row_descriptor_get + 0x94

fm_hook_insn menu_node_row_descriptor_get + 0xb8, FM_StockSettingsXp5FilmRows_nodeRowThunk, STOCK_SETTINGS_XP5_FILM_ROWS_FILM_ROW_NODE_WORD
FM_StockSettingsXp5FilmRows_nodeRowThunk:
    bl FM_StockSettingsXp5FilmRows_nodeRow
    b menu_node_row_descriptor_get + 0xbc

fm_hook_insn menu_node_row_descriptor_get + 0x154, FM_StockSettingsXp5FilmRows_childRowThunk, STOCK_SETTINGS_XP5_FILM_ROWS_FILM_ROW_CHILD_WORD
FM_StockSettingsXp5FilmRows_childRowThunk:
    bl FM_StockSettingsXp5FilmRows_childRow
    b menu_node_row_descriptor_get + 0x158

fm_hook_insn menu_node_row_descriptor_get + 0x1cc, FM_StockSettingsXp5FilmRows_subRowThunk, STOCK_SETTINGS_XP5_FILM_ROWS_FILM_ROW_SUB_WORD
FM_StockSettingsXp5FilmRows_subRowThunk:
    bl FM_StockSettingsXp5FilmRows_subRow
    b menu_node_row_descriptor_get + 0x1d0
