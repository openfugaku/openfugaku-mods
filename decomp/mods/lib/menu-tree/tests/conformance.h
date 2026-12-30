#ifndef FM_MENU_CONFORMANCE_H
#define FM_MENU_CONFORMANCE_H

#include "fm_menu.h"

/* The check every menu provider's host test runs. It is test code: no mod
 * links it. */

enum FM_MenuConformance {
    FM_MenuConformance_OK,
    FM_MenuConformance_ID_SEEN_TWICE,
    FM_MenuConformance_PARENT_MISMATCH,
    FM_MenuConformance_CHILD_COUNT,
    FM_MenuConformance_PROVIDER,
    FM_MenuConformance_TOO_LARGE,
};

/* Walk the published tree and report the first violation. */
enum FM_MenuConformance FM_Menu_checkRegistered(void);

#endif
