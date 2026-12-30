/* The positions of the focus for a stack of photos, in lens units. Units grow towards the camera; their zero is where the
 * caller's table has it. Integers only, and no 64-bit divide of the compiler's.
 *
 * A lens' table gives its position at some distances from the sensor. Between two of them the position is linear in
 * 1/distance. The last distance stands for infinity. */
#ifndef FM_FOCUS_POSITIONS_H
#define FM_FOCUS_POSITIONS_H

struct fm_focus_table {
    const short *units;             /* falling */
    const unsigned short *mm;       /* rising, the last one is infinity */
    unsigned int last;              /* index of the last entry, at least 1 */
};

/* 1 = the numbers can be a lens' table: some lenses have none, and zeros or something else in its place */
unsigned int FM_FocusTable_valid(const struct fm_focus_table *table);

/* The distance in thousandths of a mm at a position; 0 = infinity. Nearer than the table: its nearest point */
unsigned int FM_FocusTable_distance(const struct fm_focus_table *table, int position);

/* The position for a distance in thousandths of a mm. *there = 0: the table does not go that near or that far, and the
 * answer is its end */
int FM_FocusTable_position(const struct fm_focus_table *table, unsigned int um, unsigned int *there);

/* The step between two positions of a stack from near to far, in tenths of a unit; 0 = not known.
 * f_number: 100 x the F number; blur: the circle of confusion in 1/100 um; sensitivity: how far one unit moves the image,
 * in 1/100 um (0xffff: the lens does not say) */
unsigned int FM_FocusSteps_tenths(unsigned int f_number, unsigned int blur, unsigned int sensitivity);

/* The positions between the marks a and b, given in any order; far and near: how far the lens may go. The first position is
 * one step nearer than the near mark, or the limit. The last is the first one at least half a step behind the far mark, so
 * less than one and a half; when the lens does not go so far, its limit, and all steps get a little smaller.
 * Returns the number of positions, 0 = none possible (then first and last are not written) */
unsigned int FM_FocusSteps_count(int a, int b, unsigned int tenths, int far, int near, int *first, int *last);

/* Position k of n (0 = first; n at least 2): the rounding is spread over all steps, so they differ by at most one unit */
int FM_FocusSteps_position(int first, int last, unsigned int n, unsigned int k);

#endif
