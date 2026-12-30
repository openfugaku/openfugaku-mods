#ifndef FM_MENU_ANIMATIONS_SETTINGS_H
#define FM_MENU_ANIMATIONS_SETTINGS_H

#include "x70_settings.h"

extern volatile int menu_animations_enabled;
extern struct x70_settings_file animation_settings;
int FM_MenuAnimations_reduceMotion(void);

#endif
