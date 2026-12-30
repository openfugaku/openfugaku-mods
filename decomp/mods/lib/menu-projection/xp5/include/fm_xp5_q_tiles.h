#ifndef FM_XP5_Q_TILES_H
#define FM_XP5_Q_TILES_H

/* Q menu tiles of an X-Processor 5 body: the actions a person put on tiles of the stock Q grid.
 * lib/menu-projection/xp5 owns the table and draws it; lib/q-tiles-settings saves it. */
#include <stdbool.h>

#include "fm_action.h"

enum {
    /* Banks (custom setting slots with their own Q grid) and the most tiles a bank holds. */
    FM_PROJECTION_Q_BANKS = 8,
    FM_PROJECTION_Q_TILES_MAX = 16,
    /* Actions a Q tile can show. */
    FM_PROJECTION_Q_ACTIONS_MAX = 16,
};

/* The actions a tile can show, in registration order, and how many. */
extern FM_ActionId FM_Projection_qActions[FM_PROJECTION_Q_ACTIONS_MAX];
extern unsigned int FM_Projection_qActionCount;
/* Tiles per bank on this body (at most FM_PROJECTION_Q_TILES_MAX). */
extern const unsigned int FM_Projection_qTileCount;

/* The action assigned to a tile of a bank, or 0 when the stock tile owns it (also out of range). */
FM_ActionId FM_Projection_qTile(unsigned int bank, unsigned int tile);
/* Assigns an action to a tile (0 gives the tile back to stock); false when out of range. */
bool FM_Projection_qTileAssign(unsigned int bank, unsigned int tile, FM_ActionId action);

/* Optional parts, bound when the providing source is linked and null otherwise:
 * - attach: the Q menu extension of lib/menu-projection/xp5 (nonzero: failed),
 * - sync: copies saved assignments into the table once they have loaded,
 * - changed: the table changed, save it. */
#if defined(FM_PROJECTION_Q_ATTACH_PROVIDER)
#define FM_PROJECTION_Q_ATTACH_BINDING
#else
#define FM_PROJECTION_Q_ATTACH_BINDING __attribute__((weak))
#endif
#if defined(FM_PROJECTION_Q_SETTINGS_PROVIDER)
#define FM_PROJECTION_Q_SETTINGS_BINDING
#else
#define FM_PROJECTION_Q_SETTINGS_BINDING __attribute__((weak))
#endif
int FM_Projection_attachQTiles(void) FM_PROJECTION_Q_ATTACH_BINDING;
void FM_Projection_qTilesSync(void) FM_PROJECTION_Q_SETTINGS_BINDING;
void FM_Projection_qTilesChanged(void) FM_PROJECTION_Q_SETTINGS_BINDING;

#endif
