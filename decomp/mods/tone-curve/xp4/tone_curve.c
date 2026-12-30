/* TONE CURVE on the X-T3 5.11: the X-T20 port's popup editor (../xpp/tone_curve.c, README.md),
 * built unchanged for the X-Processor 4.
 *
 * x70mod.h defines X70_INIT_LATE for XPP targets only. The XP4 link keeps the same
 * `.xpp.late_start.*` list (decomp/tools/mod_sd_card_a7.py), and lib/xpp-settings runs it from
 * xpp_settings_late_start, its entry hook on ui_display_off_policy, which the X-T3 images link.
 * This unit gives the port's start() that list entry. */
#include "x70mod.h"

#ifndef X70_INIT_LATE
#define X70_INIT_LATE(fn) static void (*const x70_init_late_entry_##fn)(void) \
    __attribute__((used, section(".xpp.late_start." #fn))) = (fn)
#endif

#include "../xpp/tone_curve.c"
