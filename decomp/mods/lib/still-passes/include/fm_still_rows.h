#ifndef FM_STILL_ROWS_H
#define FM_STILL_ROWS_H

/* The EXR II worker dispatches one row-local stage at a time. Each callback
 * receives a disjoint span of the raster and the lane that owns it. */
typedef void (*FM_StillRowFn)(const void *context, unsigned char *rows, unsigned int count,
                              unsigned int stride, unsigned int first, unsigned int lane);
/* The same over `bytes` of each row from byte `at` of the walked plane's; `tile` is the first of them. */
typedef void (*FM_StillTileRowsFn)(const void *context, unsigned char *tile, unsigned int count, unsigned int stride,
                                   unsigned int first, unsigned int at, unsigned int bytes, unsigned int lane);
struct FM_StillRowJob {
    FM_StillRowFn rows;
    const void *context;
    unsigned int order;
    FM_StillTileRowsFn tile;            /* with tile_rows: core 1's claims are tiles (lib/plane-bands) */
    unsigned int tile_rows, tile_bytes; /* 0: whole rows */
    unsigned int first_row; /* the plane row of the walked plane's first row: callbacks get plane rows */
    unsigned int left;      /* bytes from the start of a plane row to the walked plane's first column */
};
/* A split sequential stage (FM_StillStage.margin): walk 0 writes rows
 * split..height-1 on CPU0 and walk 1 rows 0..split-1, on core 1 when it takes
 * the job. step makes one call of a walk: 1 finished, 0 more to do, -1
 * refused; *done is the walk's next unwritten row, and a call writes at most
 * margin rows. Walk 0's first call has run, and `below` holds the original
 * rows split.. that walk 1 reads, before the worker is offered. Each walk's
 * storage is its own: `owned` lists walk 1's, which the worker drops from its
 * cache when it starts and cleans to memory when it ends. `share` is the
 * runner's answer: core 1's share of the rows at the speeds the two walks
 * just ran, in 256ths (the rows one walk had written when the other
 * finished), or 0 when the walks did not both finish on their own cores. */
struct FM_StillSplitJob {
    int (*step)(void *context, unsigned int walk, unsigned int *done);
    void *context;
    unsigned int split, height, margin;
    const void *below;
    unsigned int below_bytes;
    struct { void *storage; unsigned int bytes; } owned[2];
    unsigned int share;
};
/* Runs both walks over the plane at base (rows pitch bytes apart, row_bytes
 * of pixels) and joins them: 0 shared with core 1, 1 CPU0 alone, 2 core 1
 * canceled before it took the job, 3 core 1 stopped inside walk 1 (withhold
 * the still). Except after 3, the plane is clean in memory and out of CPU0's
 * cache. Provided by lib/still-passes/exr2/workers. */
unsigned int FM_StillRunSplitStage(unsigned char *base, unsigned int pitch, unsigned int row_bytes,
                                   struct FM_StillSplitJob *, unsigned int *core1_rows);

/* Startup only: a development probe takes every span in place of its row
 * callback, on either core, and makes the callback's call itself. A probe
 * declares it with FM_STILL_ROW_PROBE(function). */
typedef void (*FM_StillRowProbe)(const struct FM_StillRowJob *, unsigned char *rows, unsigned int count,
                                 unsigned int stride, unsigned int first, unsigned int lane);
void FM_StillProbeRows(FM_StillRowProbe probe);
#ifndef FM_STILL_ROW_PROBE_H
#include "target/fm_still_row_probe.h"
#endif

#endif
