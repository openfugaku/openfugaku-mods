#ifndef FM_STILL_DRAWN_H
#define FM_STILL_DRAWN_H

#include <stddef.h>

/* RANDOM EFFECTS: a look drawn for one picture. While one stands, each effect
 * it covers takes its values from it in place of its own settings; nothing is
 * written to those. An effect asks in its latch.
 *   halo strength and halo_color as HALATION stores them; clarity the signed strength, 0 off
 *   leak 0 none, else 1 + level; leak_color; leak_expired 0 or 1
 *   border 0 none, 1 OFF, else 2 + style */
struct FM_StillDrawnLook {
    volatile signed char enabled, active, halo, halo_color, clarity, leak, leak_color, leak_expired, border;
};

/* This picture's drawn look, NULL when the user's settings hold. */
const struct FM_StillDrawnLook *FM_StillDrawn(void);

/* Startup only: a provider that offers drawn looks names where it keeps the
 * standing one, which is drawn while its `active` is set. */
void FM_StillDrawnUse(const struct FM_StillDrawnLook *look);

#endif
