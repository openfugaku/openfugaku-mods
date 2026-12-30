#ifndef XT4_OWN_SETTINGS_H
#define XT4_OWN_SETTINGS_H

/* MY MENU SETTING's rows (xt4_my_menu_setting.c), for the X-T4's answers to lib/menu-provider-stock/xp4
 * (xt4_own_settings.c). */
#include "fm_stock_menu_xp4.h"

void Focalized_xt4MyMenuRow(const struct menu_table *table, unsigned int raw, struct FM_StockMenuXp4OwnRow *out);
int Focalized_xt4MyMenuRun(const struct menu_table *table, unsigned int raw);
int Focalized_xt4MyMenuOwns(unsigned int property);
enum FM_StockMenuXp4Own Focalized_xt4MyMenuChoose(const struct menu_table *table, unsigned int raw,
                                                  unsigned int property, unsigned int key);

#endif
