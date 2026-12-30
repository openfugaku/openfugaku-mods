#ifndef FM_NOISE_FLOOR_H
#define FM_NOISE_FLOOR_H

#include <stdbool.h>

/* FM_NOISE_FLOOR_GAIN: 1 where the engine takes a gain for the level instead
 * of naming levels of its own (fm_still_noise.h). */
#ifndef __has_include
#define __has_include(header) 0
#endif
#if __has_include(<target/fm_still_noise_gain.h>)
#include <target/fm_still_noise_gain.h>
#else
#define FM_NOISE_FLOOR_GAIN 0
#endif
/* The lowest level stock's own menu lists. */
#if __has_include(<target/fm_noise_floor_stock.h>)
#include <target/fm_noise_floor_stock.h>
#else
#define FM_NOISE_FLOOR_STOCK (-4)
#endif

/* Add the engine's levels below stock's lowest to NOISE REDUCTION, from
 * FM_BootSettings and whenever that changes. */
void FM_NoiseFloor_offer(bool offered);

#endif
