#include "x70mod.h"
#include "fm_event.h"
#include "x70mod.h"
#include "api.h"
#include "x70_menu.h"
#include "menu_movie_target.h"

extern struct x70_menu_node ui_movie_menu_node;
extern const struct x70_menu_child ui_movie_menu_children[];
extern const struct x70_menu_record ui_movie_menu_records[];

/* The selected body's stock MOVIE SET-UP rows (X70 4, X30 5), read from ROM. */
#define STOCK_ROWS FUJIMOD_MOVIE_MENU_STOCK_ROWS
X70_SHARED static struct x70_menu_child children[STOCK_ROWS + X70_MENU_EXTRA + 1] = X70_MENU_EMPTY_CHILDREN;
X70_SHARED static struct x70_menu_record records[STOCK_ROWS + X70_MENU_EXTRA];
X70_SHARED static const struct x70_menu_item *items[X70_MENU_EXTRA];
X70_SHARED struct x70_menu_binding x70_menu_movie = {
    .node = &ui_movie_menu_node, .stock_children = ui_movie_menu_children,
    .stock_records = ui_movie_menu_records, .stock_rows = STOCK_ROWS,
    .children = children, .records = records, .ui_modes = 1u << 3,
    .capacity = X70_MENU_EXTRA, .items = items, .plain_rows = 1,
};
X70_MENU_BINDING_CHECKED(x70_menu_movie);
static void stock_rows(void) { x70_menu_bind_stock_rows(&x70_menu_movie); }
FM_ON(FM_BootSettings, stock_rows);
static void initialize(void) { x70_menu_bind(&x70_menu_movie); }
FM_ON(FM_BootScreenOn, initialize);
X70_MENU_NODE_WORD(ui_movie_menu_node, 0x18, children, ui_movie_menu_children, FM_PHASE_STARTUP);
X70_MENU_NODE_WORD(ui_movie_menu_node, 0x1c, records, ui_movie_menu_records, FM_PHASE_MAIN);
