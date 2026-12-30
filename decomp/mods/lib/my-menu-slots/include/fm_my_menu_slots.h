/* A MY MENU profile for each of a camera's custom settings, C1 first. */
#ifndef FM_MY_MENU_SLOTS_H
#define FM_MY_MENU_SLOTS_H

#include "fm_my_menu_runtime.h"

#define FM_MY_MENU_CUSTOM_SLOTS 7

/* The profile custom setting `slot` (0 is C1) opens: steps through GLOBAL and
 * the profiles, or only reads it with a step of 0. Its name, or NULL while
 * the profiles are not available. */
const char *FM_MyMenu_slotStep(unsigned int slot, int step);
/* Show the profile of `slot`, or the active one if it has none (or -1). */
bool FM_MyMenu_showSlot(int slot);

#endif
