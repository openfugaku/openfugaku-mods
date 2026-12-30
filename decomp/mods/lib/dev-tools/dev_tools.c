/* The page of developer tools. The scene capture row is still written by hand
 * and points at &dev_tools_item; the build writes that record for this page. */
#include "fm_menu_declare.h"

#ifdef FM_XT20_STOCK_MENU
FM_MENU(dev_tools, PAGE("DEVELOPER SETTING"));
FM_MENU_ATTACH(dev_tools, IN(fujimod_page), ORDER(496));
#else
FM_MENU(dev_tools, PAGE("DEVTOOLS"));
FM_MENU_ATTACH(dev_tools, IN(setup));
#endif
