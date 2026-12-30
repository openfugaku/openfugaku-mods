/* The body registers its stock action provider when the camera starts. */
#include "fm_stock_action.h"
#include "fm_event.h"

FM_ON(FM_BootScreenOn, FM_StockAction_boot);
