/* The hooks of burst.c as plain functions: the check calls them as stock would. */
#ifndef BURST_HOST_X70MOD_H
#define BURST_HOST_X70MOD_H
#include "fm_mod_declarations.h"
#define FM_STOCK(function) function##_stock
#define FM_HOOK_ENTRY(function, handler) \
    void function##_stock(unsigned int, unsigned int, unsigned int, unsigned int); \
    void hooked_##function(unsigned int a, unsigned int b, unsigned int c, unsigned int d) { handler(a, b, c, d); }
#define FM_HOOK_ENTRY_ARGS(function, handler) _Static_assert(1, "")
#define FM_HOOK_BL_SITE(site, handler) unsigned char *hooked_##site(unsigned int slot) { return handler(slot); }
#endif
