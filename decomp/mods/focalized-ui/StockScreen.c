/* A screen stock draws itself. Opening its node leaves the menu: stock's
 * display is uncovered and stock opens the row. */
#include "MenuStack.h"

#include "fm_menu_declare.h"
#include "session_platform.h"

void StockScreen(const struct FM_MenuView *view)
{
    (void)Focalized_sessionShowStockScreen(view->id);
}
FM_MENU_VIEW(StockScreen);
