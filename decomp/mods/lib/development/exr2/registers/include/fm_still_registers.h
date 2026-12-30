/* lib/development/exr2/registers: the still engine's eleven register-copy sites.
 *
 * A shot programs the still engine once through these group writers; each
 * calls image_registers_read(source block, copy table, count). The library
 * replaces those calls. Filters declare word transforms and per-copy callbacks:
 *
 *     static const struct still_register_filter filter = { .active = ..., .before = ..., .after = ... };
 *     static X70_SHARED struct still_register_filter_state state;
 *     FM_ON(FM_BootSettings, register_filter);   // calls FM_Development_addRegisterFilter(&filter, &state)
 *
 * Filters run in registration order. With no active word filter the stock
 * copier runs unchanged; otherwise the library copies each descriptor itself,
 * passing every word through the active word filters. Copies that match no
 * table report STILL_REGISTER_TABLE_UNKNOWN. */
#ifndef STILL_REGISTERS_H
#define STILL_REGISTERS_H

#include "still_register_bank.h"

#include "fm_register_filters.h"

/* Destination address of a word in the still engine's register bank. */
#define STILL_REGISTER(offset) (STILL_REGISTER_BANK + (offset))

/* 0 when registered. Refuses a null argument, a null active(), and a state
 * that is already registered. */
int FM_Development_addRegisterFilter(const struct still_register_filter *filter, struct still_register_filter_state *state);

#endif
