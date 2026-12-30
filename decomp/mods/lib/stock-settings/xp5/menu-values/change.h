#ifndef FM_STOCK_SETTINGS_XP5_MENU_VALUES_CHANGE_H
#define FM_STOCK_SETTINGS_XP5_MENU_VALUES_CHANGE_H

/* Stock's "change a setting" command of the shooting display, as settings.c
 * describes and defines it, for the part's second caller: a setting by
 * stock's own number (native.c). */

#include <stdint.h>

/* For checks and emulator runs. */
struct FM_StockSettingsXp5State {
    uint32_t reads, applies, refused_busy, refused_screen;
    /* Stock's availability of the row of the setting read last. */
    uint32_t last_row_availability;
    uint32_t committed, failed;
    /* The latest change handed to stock: stock's setting, the key, and what
     * the run of the pending command answered. */
    uint32_t last_setting, last_key;
    int32_t last_run;
    /* The machine's state when that run returned. */
    uint32_t last_state;
    /* Changes by stock's own numbers: handed to stock, refused because the
     * setting is not one of the plain kind, refused because stock holds the
     * choice. */
    uint32_t native_applies, native_refused_kind, native_refused_held;
};
extern struct FM_StockSettingsXp5State FM_StockSettingsXp5_state;

/* The state word of the machine that changes settings from the shooting
 * display: zero at rest. */
uint16_t FM_StockSettingsXp5_changeState(void);
/* Stock's shooting display is at rest. */
int FM_StockSettingsXp5_shootingScreen(void);
/* The key of the choice stock's menu shows for `setting`. */
uint32_t FM_StockSettingsXp5_shown(uint32_t setting);
/* Hands the change to stock: the command with the caller's source word, one
 * run of the machine's step, and the command cleared as stock's UI loop
 * clears it. The caller has checked that the display is at rest and the
 * machine too. */
void FM_StockSettingsXp5_start(uint32_t setting, uint32_t key, uint32_t source);

#endif
