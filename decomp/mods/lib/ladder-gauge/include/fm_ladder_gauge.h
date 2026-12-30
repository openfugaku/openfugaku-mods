/* A vertical ladder gauge as boxes: ticks at even values around 0, one
 * marker at the value shown, larger values higher, and an arrow past the end
 * of the scale for a value beyond it. All sizes are in the units of the box
 * the ladder fills; boxes are centered across it. */
#ifndef FM_LADDER_GAUGE_H
#define FM_LADDER_GAUGE_H

#include <stdbool.h>
#include <stdint.h>

struct FM_LadderGauge {
    uint16_t width, height;                 /* the box the ladder fills */
    int16_t reach;                          /* the largest value each side of 0 */
    int16_t tick_every;                     /* a tick at each multiple of this value */
    uint16_t tick_width, tick_height;
    uint16_t zero_width;                    /* the tick at 0 */
    uint16_t marker_width, marker_height;
    /* Rows kept free past each end of the scale for the arrow: arrow_bars
     * bars of arrow_bar_height rows, the widest (arrow_width) next to the
     * marker at the end, each next one narrower, arrow_gap rows from the
     * marker. All zero: no arrow, and the scale reaches the box's edges. */
    uint16_t end_space;
    uint16_t arrow_width, arrow_bar_height, arrow_gap;
    uint16_t arrow_bars;
};

struct FM_LadderGaugeBox {
    int16_t left, top;
    uint16_t width, height;
};

/* Whether every tick and every marker position lies inside the box. */
bool FM_LadderGauge_valid(const struct FM_LadderGauge *gauge);

/* Ticks each side of 0: tick numbers run from -count to count. */
int FM_LadderGauge_tickCount(const struct FM_LadderGauge *gauge);

/* The tick at value tick * tick_every. */
struct FM_LadderGaugeBox FM_LadderGauge_tick(const struct FM_LadderGauge *gauge, int tick);

/* The marker for value, held at the ends of the scale beyond reach. Its
 * middle row is the middle row of the tick at the same value. */
struct FM_LadderGaugeBox FM_LadderGauge_marker(const struct FM_LadderGauge *gauge, int value);

/* Which side of the scale value lies beyond: 1 above reach, -1 below
 * -reach, 0 on the scale. */
int FM_LadderGauge_beyond(const struct FM_LadderGauge *gauge, int value);

/* Bar number bar (0 next to the marker, up to arrow_bars - 1 at the tip) of
 * the arrow past the end of the scale on side (1 the top, -1 the bottom),
 * pointing away from the scale. */
struct FM_LadderGaugeBox FM_LadderGauge_arrow(const struct FM_LadderGauge *gauge, int side, int bar);

#endif
