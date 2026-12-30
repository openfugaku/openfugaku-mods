/* X70 hyperfocal focus target (lib/hyperfocal).
 *
 * With the X70 lens position model of snap-focus/gen_distance_table.py,
 * pulses = INF + 267 * f^2 / (u - f), and the hyperfocal distance
 * H = f^2 / (N c) + f, the target reduces to INF + 267 * N * c (c in mm). */
#ifndef FM_HYPERFOCAL_X70_H
#define FM_HYPERFOCAL_X70_H

#include "fm_hyperfocal.h"

#define FM_HYPERFOCAL_INFINITY_PULSES (-119)  /* lens counter at infinity */
#define FM_HYPERFOCAL_PULSES_PER_MM 267

/* 100 * N of the F-number the shooting display shows (560 = F5.6), held to
 * F2.8..F16; without a displayed value F2.8, whose target is farthest. */
unsigned int FM_hyperfocalFNumber(void);

/* The lens counter pulses of the hyperfocal distance at that F-number for a
 * circle of confusion of coc_um micrometers. Truncation rounds toward
 * infinity, so the far limit stays at infinity. */
int FM_hyperfocalPulses(unsigned int coc_um);

#endif
