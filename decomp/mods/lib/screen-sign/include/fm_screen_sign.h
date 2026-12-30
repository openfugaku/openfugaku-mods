#ifndef FM_SCREEN_SIGN_H
#define FM_SCREEN_SIGN_H

#include <stdint.h>
#include "osd_rle.h"

/* A sign is a bitmap of cells, at most FM_SCREEN_SIGN_CELLS wide and high.
 * Bit (width - 1 - x) of rows[y] is the cell at column x of row y. To change
 * a sign's shape, change its rows. */
enum { FM_SCREEN_SIGN_CELLS = 30 };
struct FM_ScreenSign {
    uint8_t width, height;
    const uint32_t *rows;
};

/* Where a sign goes: its top left pixel, the pixels per cell, the color of
 * its cells and the color of the edge. The edge is one cell wide on every
 * side, diagonals included, outside the sign's own box: the placed sign
 * covers (width + 2) by (height + 2) cells from (left - scale, top - scale).
 * An edge color of zero draws no edge. */
struct FM_ScreenSignPlace {
    const struct FM_ScreenSign *sign;
    int left, top;
    unsigned int scale;
    unsigned int color, edge;
};

/* The most spans one row can hold. */
enum { FM_SCREEN_SIGN_SPANS = FM_SCREEN_SIGN_CELLS + 2 };

/* 1 when the place can be drawn: a sign within the cell limit with rows, a
 * scale of at least one, and the whole box with its edge at coordinates
 * that are not negative. */
int FM_ScreenSign_valid(const struct FM_ScreenSignPlace *place);

/* The spans of pixel row y, sorted and disjoint, neighbors of one color
 * joined; 0 for a row outside the placed sign or an invalid place. spans
 * holds FM_SCREEN_SIGN_SPANS entries. */
unsigned int FM_ScreenSign_row(const struct FM_ScreenSignPlace *place, unsigned int y,
                               struct osd_rle_span *spans);

/* The color a sign is drawn in, as a span's color (red, green, blue, alpha
 * from the high byte down): standard on stock's standard display. On a
 * display that has a style of its own (styled is not 0: the viewfinder's
 * Classic Display) the sign takes the color stock draws its own indicators
 * in there, opaque. */
unsigned int FM_ScreenSign_color(unsigned int standard, int styled, uint8_t red, uint8_t green,
                                 uint8_t blue);

/* Keeps the display in step with a sign whose state changes on a key, when
 * stock has no reason of its own to draw the display again. The display a
 * sign is on is drawn when stock composes it, and a sign is painted only
 * then: on the rear screen or in the viewfinder, whichever stock composes
 * for. The owner
 *  - tells what the sign should show whenever that changes
 *    (FM_ScreenSign_want; 0 is "no sign");
 *  - tells what it showed each time the shooting display was composed
 *    (FM_ScreenSign_showed, in its painter, also when it painted nothing);
 *  - asks FM_ScreenSign_stale after a change and at later moments of its
 *    choice: not 0 means the display that was composed last still shows the
 *    old state, and the owner asks stock to compose once more.
 * A display stock composes for another reason (the eye moves to the
 * viewfinder, a readout changes) shows the state of that moment, and stale
 * is 0 again without a request. Words are written by one task each. */
struct FM_ScreenSignSync {
    volatile unsigned int wanted, shown;
    /* For checks and emulator runs: times stale answered not 0. */
    volatile unsigned int requests;
};
void FM_ScreenSign_want(struct FM_ScreenSignSync *sync, unsigned int state);
void FM_ScreenSign_showed(struct FM_ScreenSignSync *sync, unsigned int state);
int FM_ScreenSign_stale(struct FM_ScreenSignSync *sync);

#endif
