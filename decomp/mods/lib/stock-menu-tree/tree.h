#ifndef FM_STOCK_MENU_TREE_INTERNAL_H
#define FM_STOCK_MENU_TREE_INTERNAL_H

/* Shared by provider.c and actions.c. */
#include <stdint.h>
#include "fm_stock_menu.h"
#include "fm_stock_menu_tree.h"

enum {
    PAGE_LIMIT = FM_ID_STOCK_MENU_LAST - FM_ID_STOCK_MENU_FIRST,  /* the root takes the last number */
    TEXT_BYTES = 192,
};

/* The setting or command row an id names, or 0. */
int FM_StockMenuTree_row(FM_MenuId id, struct FM_StockMenuItem *item);
enum FM_MenuStatus FM_StockMenuTree_status(const struct FM_StockMenuItem *item);
/* Nonzero when a choice stands for a page of choices of its own. */
int FM_StockMenuTree_isGroup(const struct FM_StockMenuItem *choice);
FM_MenuId FM_StockMenuTree_pageId(FM_StockMenuPage page);
/* Stock text `resource` without the pictures of stock's font, runs of
 * spaces as one; `glyph` (may be null) takes the first picture. Returns the
 * bytes written, 0 for no text. */
unsigned int FM_StockMenuTree_text(FM_StockResource resource, char *utf8, unsigned int capacity, uint32_t *glyph);
void FM_StockMenuTree_setText(struct FM_Text *out, FM_StockResource resource, uint32_t *glyph);
/* The choice with key `key` inside a choice of page `page` that stands for a
 * list of its own: 1 with its row and *group that choice's key, else 0.
 * Stock answers such a key for the outer setting while the inner choice is
 * in use (FILM SIMULATION answers ACROS+Ye's key). */
int FM_StockMenuTree_innerByKey(FM_StockMenuPage page, unsigned int key, FM_StockMenuRow *inner, unsigned int *group);
/* Row `item`'s name: the body's own words where stock writes the name with
 * pictures that stand for words (FM_StockMenu_rowWords), else stock's
 * caption as FM_StockMenuTree_text gives it. `glyph` as there. */
void FM_StockMenuTree_setName(struct FM_Text *out, const struct FM_StockMenuItem *item, uint32_t *glyph);

#endif
