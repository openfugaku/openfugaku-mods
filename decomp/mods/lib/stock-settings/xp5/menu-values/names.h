#ifndef FM_STOCK_SETTINGS_XP5_MENU_VALUES_NAMES_H
#define FM_STOCK_SETTINGS_XP5_MENU_VALUES_NAMES_H

/* The names of the choices this part offers, by the key stock's value
 * tables give each choice on this generation (the row of the setting's
 * table). The words are this project's own text, in the wording of the
 * camera's menu; no stock text resource is read. */

#include <stdint.h>

struct FM_StockSettingsXp5Name {
    uint16_t key;
    /* The key of the menu row that stands for this choice when the menu
     * lists a group instead (a filter of MONOCHROME or ACROS), or the key
     * itself. */
    uint16_t row;
    const char *name;       /* as shown */
    const char *saved_name; /* lower case, for saved settings */
};

extern const struct FM_StockSettingsXp5Name FM_StockSettingsXp5_filmNames[];
extern const unsigned int FM_StockSettingsXp5_filmNameCount;
extern const struct FM_StockSettingsXp5Name FM_StockSettingsXp5_whiteBalanceNames[];
extern const unsigned int FM_StockSettingsXp5_whiteBalanceNameCount;
extern const struct FM_StockSettingsXp5Name FM_StockSettingsXp5_dynamicRangeNames[];
extern const unsigned int FM_StockSettingsXp5_dynamicRangeNameCount;

#endif
