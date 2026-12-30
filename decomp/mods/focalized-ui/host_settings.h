#ifndef FOCALIZED_HOST_SETTINGS_H
#define FOCALIZED_HOST_SETTINGS_H

/* Stock's MENU STYLE setting and the app it selects
 * (host_settings_x70_110.c). */

#include "app.h"

/* Whether stock's menu style is FUJIMOD. */
int Focalized_fujimodStyle(void);
/* The FUJIMOD menu replaces stock's on the output that shows. */
int Focalized_replacesStockMenu(void);
/* The app the current style shows. */
enum Focalized_AppChoice Focalized_styleApp(void);
void Focalized_requestStyle(void);
void Focalized_stepStyle(void);

#endif
