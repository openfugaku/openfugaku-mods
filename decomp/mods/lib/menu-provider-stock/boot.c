/* The body registers its stock menu provider when the camera starts. */
#include "fm_stock_menu_native.h"
#include "fm_event.h"

FM_ON(FM_BootScreenOn, FM_StockMenu_boot);
