/* The enrollment half of lib/menu-stock-choices as a card without enrolled choices sees it: no
 * choice, nothing to restore or save. Weak, so the real definitions (stock_choices.c) replace them
 * when that library is on the card. */
#include "x70mod.h"
#include "xpp_menu_stock.h"

struct x70_persistent_stock_choice;

__attribute__((weak)) const struct x70_persistent_stock_choice *x70_stock_choices[XPP_STOCK_CHOICES];

__attribute__((weak)) const struct x70_persistent_stock_choice *x70_stock_choice_of(unsigned int setting)
{
    (void)setting;
    return 0;
}

__attribute__((weak)) unsigned int x70_stock_choice_remembered(const struct x70_persistent_stock_choice *choice)
{
    (void)choice;
    return 0;
}

__attribute__((weak)) void x70_stock_choice_changed(unsigned int setting)
{
    (void)setting;
}

__attribute__((weak)) void xpp_menu_stock_restore_shown(unsigned int setting, unsigned int from, unsigned int to)
{
    (void)setting;
    (void)from;
    (void)to;
}
