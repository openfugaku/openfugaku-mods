/* X70 stock settings calls for shared sources on the X-T20 2.11 (README.md). The X70
 * functions have no located counterpart under their names on this body; these are the
 * routines with the same role and arguments, called as stock calls them. */

/* Target symbols (decomp/mods/targets/xt20-211.json). */
unsigned int setp_effective_get(unsigned int property);
void setp_apply_row(unsigned int property, unsigned int row);

unsigned int ui_setting_current_value(unsigned int setting);
void ui_apply_setting(unsigned int setting, unsigned int value_code);

/* lib/menu/xpp's entry hook on setp_effective_get keeps menu-engine state (note_open builds the entry
 * tables and records the open table): it belongs to the ui task, where stock calls the getter. A
 * caller here may be on another task (lib/shape-state's "screen" encode runs on lib/settings' timer,
 * x100f-212 contracts review), so when that hook is linked this calls the stock body past it
 * (setp_effective_get_hook_stock), which answers a stock property exactly as the hook falls
 * through to. Weak: a card without lib/menu calls the stock entry. */
extern void setp_effective_get_hook_stock(void) __attribute__((weak));

/* The effective value of a property; 0x7ffffffe when it is not allowed, as on the X70. */
unsigned int ui_setting_current_value(unsigned int setting)
{
    unsigned int (*stock_body)(unsigned int);
    if (!setp_effective_get_hook_stock)
        return setp_effective_get(setting);
    __asm__("" : "=r"(stock_body) : "0"(setp_effective_get_hook_stock));
    return stock_body(setting);
}

/* Apply a value code (the row key of the property's stock value list) as stock's
 * commit handlers do. Stock saves the result with its settings: a mod calling this
 * changes persistent camera state and declares that in its audit. */
void ui_apply_setting(unsigned int setting, unsigned int value_code)
{
    setp_apply_row(setting, value_code);
}
