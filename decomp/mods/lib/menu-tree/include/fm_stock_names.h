#ifndef FM_STOCK_NAMES_H
#define FM_STOCK_NAMES_H

#include "fm_menu.h"
#include <stdbool.h>

/* MY MENU stores portable names from stock-occurrences.json. The linked
 * identity implementation resolves them against the body's current rows.
 * Without occurrence data only declared mod paths are available. */
const char *FM_Menu_stockReference(FM_MenuId id);
FM_MenuId FM_Menu_stockNamed(const char *reference);
bool FM_Menu_stockPinnable(FM_MenuId id);

#endif
