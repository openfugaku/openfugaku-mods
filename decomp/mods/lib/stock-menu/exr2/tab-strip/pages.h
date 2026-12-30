#ifndef FM_STOCK_TAB_STRIP_PAGES_H
#define FM_STOCK_TAB_STRIP_PAGES_H

/* The first shown row of `page` (from 0) in a menu of `rows` rows, `per_page`
 * shown on a page, with stock's state of each row in `states`. Stock finds the
 * strip's tab for a page this way (the strip has one tab a page): a page past
 * the last one gives the last one's. -1 for no shown rows. */
int FM_StockTabStrip_firstRow(const int *states, unsigned int rows, int per_page, int page);

/* The tab stock highlights for `page` of the menu with root index `root`;
 * `short_menu` is the shooting menu in the mode with two tabs. */
unsigned int FM_StockTabStrip_tab(unsigned int root, int short_menu, unsigned int page);

/* The page shown beside the strip while the strip has focus on the tab for
 * `page`. The last tab has every page from its own on: it shows `left`, the
 * page LEFT came from, when that is one of them. */
unsigned int FM_StockTabStrip_shownPage(unsigned int root, int short_menu, unsigned int page, unsigned int left);

#endif
