#ifndef FM_MENU_SELECTION_H
#define FM_MENU_SELECTION_H

/* Firmware compiles this library with the selected asset bundle. Standalone
 * host checks and previews link their own body unless testing its absence. */
#ifdef FM_MENU_BUILD_SELECTION
#include "fm_menu_selection.generated.h"
#else
#ifndef FM_MENU_HAS_FEATURES
#define FM_MENU_HAS_FEATURES 0
#endif
#ifndef FM_MENU_HAS_BODY
#define FM_MENU_HAS_BODY 1
#endif
#ifndef FM_MENU_HAS_STOCK_NAMES
#define FM_MENU_HAS_STOCK_NAMES 0
#endif
#endif

#if FM_MENU_HAS_FEATURES
/* The features library uses the menu for its own page. Only import its
 * visibility query when the image already links that library. */
int fm_feature_hidden(unsigned int key);
#endif

#endif
