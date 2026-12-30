/* Builds without stock occurrences can still resolve declared mod paths. */
#include "fm_stock_names.h"
#include "fm_menu_body.h"
#include "fm_menu_selection.h"

const char *FM_Menu_stockReference(FM_MenuId id)
{
#if FM_MENU_HAS_STOCK_NAMES
    return FM_MenuBody_stockReference(id);
#else
    (void)id;
    return 0;
#endif
}

FM_MenuId FM_Menu_stockNamed(const char *reference)
{
#if FM_MENU_HAS_STOCK_NAMES
    return FM_MenuBody_stockNamed(reference);
#else
    (void)reference;
    return FM_MENU_NONE;
#endif
}

bool FM_Menu_stockPinnable(FM_MenuId id)
{
#if FM_MENU_HAS_STOCK_NAMES
    return FM_MenuBody_stockPinnable(id);
#else
    (void)id;
    return false;
#endif
}
