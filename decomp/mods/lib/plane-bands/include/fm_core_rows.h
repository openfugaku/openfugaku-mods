#ifndef FM_CORE_ROWS_H
#define FM_CORE_ROWS_H
#include "fm_row_crew.h"

/* The camera's processors as a row crew (fm_row_crew.h): the caller does some of the rows, and another core the others if it
 * is free. There is one crew, for one task at a time.
 *
 * When another core took rows and does not finish them in time, they are canceled, the run waits until that core has left
 * them, at most 2 seconds, and fails. A core that hangs for longer and then goes on can still write a few lines of `shared`. */

/* The crew for runs that write and read `shared` and only read `picture`: cached addresses of whole 32-byte lines, which the
 * caller alone uses between runs. Valid until the next call. */
const struct FM_RowCrew *FM_CoreRows_on(void *shared, unsigned int shared_bytes, const void *picture, unsigned int picture_bytes);

/* The same, but a run gives all its rows to the other core and returns at once, so that the caller can do something else;
 * when that core is not free they are done at once. Then call FM_CoreRows_finish before anything uses `shared`, changes
 * `picture` or asks for a crew; it waits for the rows and returns 0 when they are not done. Without such a run it returns 1. */
const struct FM_RowCrew *FM_CoreRows_ahead(void *shared, unsigned int shared_bytes, const void *picture, unsigned int picture_bytes);
int FM_CoreRows_finish(void);

/* Since the last reset: runs another core helped with and runs it did not, and milliseconds the caller waited for it. */
struct FM_CoreRowsCounts { unsigned int helped, alone, waited; };
struct FM_CoreRowsCounts FM_CoreRows_takeCounts(void);

/* Where the other core last was, in uncached memory, for reading after it stopped: the job it claimed last, that job's work,
 * and how often the work asked FM_RowLane_live since. */
struct FM_CoreRowsReached { unsigned int nonce; FM_RowWork work; unsigned int steps; };
extern struct FM_CoreRowsReached FM_CoreRows_reached;

#endif
