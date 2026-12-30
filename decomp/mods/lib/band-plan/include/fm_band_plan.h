#ifndef FM_BAND_PLAN_H
#define FM_BAND_PLAN_H

/* 1 when no 32-byte line holds data of two rows, so each line belongs to one
 * core's rows. Rows are at address + r * stride, data [row, row + row_bytes). */
int FM_band_one_row_a_line(const void *address, unsigned int stride, unsigned int row_bytes,
                           unsigned int height);

/* The run's in-place choice. alternate > 0 alternates with the copy scheme
 * every alternate traversals of the same run counter. */
unsigned int FM_band_choose_in_place(const void *address, unsigned int stride, unsigned int row_bytes,
                                     unsigned int height, unsigned int runs, unsigned int alternate);

#endif
