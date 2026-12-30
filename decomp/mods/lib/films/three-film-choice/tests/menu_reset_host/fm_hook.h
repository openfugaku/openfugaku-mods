/* Stands in for fm_hook.h, under its include guard: x70mod.h includes the camera's from its own directory, whose entry
 * hooks are there on an x86 host and absent on an AArch64 one. The test calls the hook bodies itself, so a hook only
 * declares its target, and the stock body it wraps is the test's own stock_ function. */
#ifndef FM_HOOK_H
#define FM_HOOK_H

#include "fm_mod_declarations.h"

unsigned int stock_setp_effective_get_hook(unsigned int setting);
unsigned int stock_setp_apply_row_hook(unsigned int setting, unsigned int key);
void stock_ui_menu_settings_reset_hook(unsigned int menu);
void stock_ui_setup_settings_reset_hook(void);

#define FM_ENTRY_ARGS_STOCK(handler, type) stock_##handler
#define FM_HOOK_ENTRY_ARGS(target, handler) extern char target[]

#endif
