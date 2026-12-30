/* X-T20 MY MENU adapter used by the shared XPP row engine. */
#ifndef XPP_MENU_MY_MENU_H
#define XPP_MENU_MY_MENU_H

#include "xpp_menu_lists.h"

struct menu_table *xpp_menu_my_menu_table_for_key(unsigned int key, int opening_tab);
unsigned int xpp_menu_my_menu_home_list_for_key(unsigned int key);
/* Read the merged tab for Focal's rail preview as well as the native open tab. */
struct menu_table *xpp_menu_my_menu_presented_tab(void);
/* Return the stock table behind an editor copy, or the table itself. */
const struct menu_table *xpp_menu_my_menu_stock_table(const struct menu_table *table);
int xpp_menu_my_menu_add_group(const struct menu_table *table);
const struct menu_table *xpp_menu_my_menu_add_preview(unsigned int group);
int xpp_menu_my_menu_candidate_checked(const struct menu_table *table, unsigned int key);
int xpp_menu_my_menu_position_list(const struct menu_table *table);
/* Resolve a valid editor row to its item key, including the insert list with stock slot keys. */
unsigned int xpp_menu_my_menu_editor_item_key(const struct menu_table *table, unsigned int row);
/* The stock item's label when the editor's slot resource has only a template. */
unsigned int xpp_menu_my_menu_editor_label(const struct menu_table *table, unsigned int row);
void xpp_menu_my_menu_refresh(void);
unsigned int xpp_menu_my_menu_row_count(void);
int xpp_menu_my_menu_request(unsigned int property, unsigned int key, unsigned int *answer);
int xpp_menu_my_menu_dependency(unsigned int property, unsigned int key, unsigned int *answer);
int xpp_menu_my_menu_apply(unsigned int property, unsigned int key);
int xpp_menu_my_menu_key_press(unsigned int table, unsigned int key, unsigned int cursor_row);

extern struct menu_table xpp_menu_my_menu_table;
extern struct menu_row xpp_menu_my_menu_rows[];

#endif
