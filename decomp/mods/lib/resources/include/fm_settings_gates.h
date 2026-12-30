#ifndef FM_SETTINGS_GATES_H
#define FM_SETTINGS_GATES_H

/* The routing rule every settings gate shares (SETTINGS-GATES.md): a
 * reserved mod setting id goes to mod code, an enrolled stock-choice id to
 * its override handler, and every other id to stock. */
enum fm_settings_route {
    FM_SETTINGS_ROUTE_STOCK,
    FM_SETTINGS_ROUTE_MOD,
    FM_SETTINGS_ROUTE_CHOICE,
};
enum fm_settings_route fm_settings_gate_routes(unsigned int id);

/* The enrolled owner's selected mod key for a stock setting, or
 * X70_MOD_VALUE_NONE when no owner is enrolled or it selects a stock key. */
unsigned int x70_stock_choice_selected(unsigned int id);

/* lib/menu's value for a row returning to its parent, when linked. */
int fm_settings_return_value(int phase, unsigned int menu_key, int setting, unsigned int *value);
/* The stock live-preview context while no menu is open, when linked. */
int fm_settings_live_preview_context(unsigned int id);

/* Defined by the body's current-value form library. */
/* Nonzero with *value set when the translate gate answers the row itself. */
int fm_settings_translate_current(int phase, unsigned int menu_key, int setting, unsigned int *value);
/* Nonzero when an extra stock choice on this setting reaches the menu. */
int fm_settings_choice_attachable(unsigned int id);

#endif
