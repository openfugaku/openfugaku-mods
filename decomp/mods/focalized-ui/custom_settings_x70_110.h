#ifndef FOCALIZED_CUSTOM_SETTINGS_X70_110_H
#define FOCALIZED_CUSTOM_SETTINGS_X70_110_H

struct x70_menu_row;

/* Custom settings carry this row's setting: a stock setting CUSTOM SETTINGS
 * saves, a mod's row enrolled with lib/custom-settings and set FROM CUSTOM
 * SETTING, or a page that holds such a row. 0 without CUSTOM SETTINGS. */
int Focalized_rowCustom_x70_110(const struct x70_menu_row *row);
/* The same of a row of the menu tree: one of stock's rows, or a declared row
 * by the record that stands for it in stock's menus. */
int Focalized_treeRowCustom_x70_110(unsigned int row);
/* The selected custom setting, for the title bar's badge: its favorite slot,
 * 1 to 7; or 0 with *glyph the icon LIBRARY files show, for a file in no
 * slot; or 0 with *glyph 0 for none. */
unsigned int Focalized_customBadge_x70_110(unsigned int *glyph);

#endif
