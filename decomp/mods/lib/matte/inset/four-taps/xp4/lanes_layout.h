#ifndef FM_MATTE_LANES_LAYOUT_H
#define FM_MATTE_LANES_LAYOUT_H

/* Sizes that lanes.c and arch/arm32/lanes_loops.S share. */
#define BAND 8                  /* source rows resampled together: two in a register, four times */
#define COLUMN 11               /* words of a column of a band: the row above it, its rows, the two below it */
#define TILE 64                 /* photo pairs resampled together */
#define SPAN 256                /* words of one row pair's samples: the source under a tile */
#define ENTRIES 132             /* words: a tile's samples and the end mark */

#endif
