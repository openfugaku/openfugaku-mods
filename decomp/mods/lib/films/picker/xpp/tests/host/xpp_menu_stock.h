#ifndef XPP_MENU_STOCK_H
#define XPP_MENU_STOCK_H

struct xpp_menu_stock_label { const struct xpp_menu_text *text; };
typedef int xpp_menu_stock_hidden_fn(unsigned int key, unsigned int current);
int xpp_menu_stock_filter(unsigned int setting, xpp_menu_stock_hidden_fn *hidden);
int xpp_menu_stock_relayout(unsigned int setting);

#endif
