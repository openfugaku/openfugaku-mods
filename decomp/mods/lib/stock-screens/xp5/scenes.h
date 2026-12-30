/* Which stock screen ids are a shooting screen with its readouts. The numbers
 * are the X-H2S 7.30's (NOTES.md). No stock name: host tested. */
#ifndef FM_STOCK_SCREENS_XP5_SCENES_H
#define FM_STOCK_SCREENS_XP5_SCENES_H

#include <stdint.h>

#include "../include/fm_stock_screens.h"

/* 1 for the ids stock uses with its readouts turned, one for both portrait
 * positions. Movie has none: stock leaves its readouts as they are. */
static inline int FM_StockScreensXp5_turned(uint16_t scene)
{
    switch (scene) {
    case 0x06: case 0x08: /* start of a still mode: rear screen, viewfinder */
    case 0x37: case 0x39: /* standby */
    case 0xb2: case 0xb4: /* half-press */
    case 0xbd: case 0xbf: /* focus lock */
    case 0xcd: case 0xcf: /* continuous AF */
        return 1;
    default:
        return 0;
    }
}

/* The screen's name, or 0. */
static inline int FM_StockScreensXp5_shooting(uint16_t scene)
{
    if (FM_StockScreensXp5_turned(scene))
        return FM_STOCK_SCREEN_SHOOTING_STILL;
    switch (scene) {
    case 0x01: case 0x02: /* start of movie mode: rear screen, viewfinder */
    case 0x32: case 0x33: /* standby */
    case 0xaf: case 0xb0: /* half-press */
    case 0xba: case 0xbb: /* focus lock */
    case 0xe4: case 0xe5: /* recording */
        return FM_STOCK_SCREEN_SHOOTING_MOVIE;
    case 0x05: case 0x07: /* start of a still mode: rear screen, viewfinder */
    case 0x36: case 0x38: /* standby */
    case 0xb1: case 0xb3: /* half-press */
    case 0xbc: case 0xbe: /* focus lock */
    case 0xcc: case 0xce: /* continuous AF */
        return FM_STOCK_SCREEN_SHOOTING_STILL;
    default:
        return 0;
    }
}

/* Standby in a still mode, not turned: rear screen, viewfinder. Interval shooting has its own
 * id (0xc6), and so have the review, the drive menu and bulb. */
static inline int FM_StockScreensXp5_stillStandby(uint16_t scene)
{
    return scene == 0x36 || scene == 0x38;
}

#endif
