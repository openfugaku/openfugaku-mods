/* What a body's row library (lib/menu/rows-<target>) supplies to rows.c:
 * the stock-table facts that differ between camera firmwares. */
#ifndef X70_MENU_ROWS_BODY_H
#define X70_MENU_ROWS_BODY_H

#include "include/x70_menu_rows.h"

/* Availability of raw row `raw` of `parent` (0..3), whose declaration is
 * `item` (null for stock rows); -1 when unreadable. Declaration headings and
 * visibility callbacks are applied by rows.c. */
int x70_menu_rows_body_status(const struct x70_menu_node *parent, unsigned int raw,
                              const struct x70_menu_item *item);
/* Fill row->kind, flags, label, choice, setting and node from the stock
 * tables. rows.c has set parent, child, item, key, raw, index and status, and
 * applies the declaration's label, icon and heading afterwards. */
void x70_menu_rows_body_describe(struct x70_menu_row *row);
/* A value that changes whenever stock may report different availability for
 * `node` without a settings generation (its menu cursor state). */
unsigned int x70_menu_rows_body_epoch(const struct x70_menu_node *node);

#endif
