#ifndef X70_PLANE_BANDS_H
#define X70_PLANE_BANDS_H
#include "fm_core_jobs.h"

/* An in-place, row-local pass over a plane handed to an encoder, split
 * between CPU0 (the bottom rows) and core 1 (the top rows, in bands).
 *
 * In place (no 32-byte line holds data of two rows): core 1 runs each band
 * where it lies in the plane. It claims a band with interrupts masked, runs
 * it, cleans its lines and publishes it before unmasking, so a band it
 * claimed is finished within one band's time and no store of it can come
 * later. After its own rows CPU0 takes core 1's unclaimed bands from the top
 * down (it lowers a limit, core 1 reads the limit after each claim) and
 * waits only for the band core 1 has in hand.
 *
 * Tiles: a pass that is faster over several rows of a narrow column also
 * gives `tile`. In place, its bands are then tile_rows rows, and core 1
 * claims a band one tile (tile_bytes of each of those rows) at a time, so
 * more rows a band do not lengthen the masked section. CPU0 takes only whole
 * bands: tiles beside each other may share cache lines, rows never do. A
 * band core 1 leaves partway is finished by CPU0 once core 1 has stopped.
 *
 * Copy (any other plane): core 1 never writes the plane. It reads its rows
 * band by band into a private double buffer, runs the pass there and
 * publishes each band; CPU0 copies the published bands into the plane
 * between its own rows, waits a bounded time for the rest after them, then
 * cancels and runs whatever core 1 did not publish.
 *
 * A pass that core 1 never takes (no worker slot, or core 1 stalled
 * earlier) runs on CPU0 alone.
 *
 * Caches (private, non-coherent L1s): CPU0 cleans and invalidates the plane
 * first and cleans `shared` (the pass's tables) before submitting; core 1
 * retires its copies of FujiMod's cached memory when it claims the job
 * (lib/core1-caches: the tables live there) and of each band's rows just
 * before it reads them, and cleans each band it publishes; in the copy
 * scheme CPU0 invalidates each buffer before copying it into the plane
 * through the uncached alias. At the end CPU0 cleans and invalidates the
 * plane, so the encoder reads memory and CPU0 keeps no stale line of core
 * 1's rows. */

/* The pass: `count` rows at `rows`, `stride` bytes apart, the plane's rows
 * first_row..first_row+count-1 (a core-1 band's buffer holds copies), on
 * CPU0 (lane 0) or core 1 (lane 1). It must give the same bytes for any
 * split into row ranges. */
typedef void (*x70_plane_rows_fn)(const void *context, unsigned char *rows, unsigned int count,
                                  unsigned int stride, unsigned int first_row, unsigned int lane);

/* One tile: `bytes` of each of `count` rows from byte `at` of the row; `tile`
 * is the first of them. The same bytes as the pass's rows for any split. */
typedef void (*x70_plane_tile_fn)(const void *context, unsigned char *tile, unsigned int count, unsigned int stride,
                                  unsigned int first_row, unsigned int at, unsigned int bytes, unsigned int lane);

/* Both cores' band counters: place them in X70_SHARED (uncached) storage. */
struct x70_plane_bands_counters {
    volatile unsigned int published;         /* bands (with tiles, tiles) core 1 finished */
    volatile unsigned int copied;            /* copy: bands CPU0 copied */
    volatile unsigned int claimed;           /* in place: bands (tiles) core 1 claimed */
    volatile unsigned int limit;             /* in place: bands (tiles) from here on are CPU0's */
};

struct x70_plane_bands {
    struct FM_CoreJob *core1;                 /* X70_SHARED */
    struct x70_plane_bands_counters *counters; /* X70_SHARED */
    unsigned char *buffers[2];               /* copy: 32-byte aligned, band_rows * stride each */
    unsigned int band_rows, buffer_bytes;
    x70_plane_rows_fn rows;
    const void *context;
    const void *shared;                      /* read by the pass on both cores */
    unsigned int shared_bytes;
    unsigned int plane_ready;                /* 1: the caller cleaned and invalidated the plane and only read it since */
    unsigned int meet;                       /* 1: in the copy scheme the cores meet (x70_plane_bands_meet_enabled) */
    x70_plane_tile_fn tile;                  /* in place: 0, or the pass over a tile */
    unsigned int tile_rows, tile_bytes;      /* a multiple of band_rows; whole cache lines */
};

struct x70_plane_bands_result {
    unsigned int core1_bands;                /* bands of band_rows rows core 1 ran whole */
    unsigned int status;                     /* 0 shared, 1 CPU0 alone, 2 core 1 canceled at the deadline (copy),
                                              * 3 core 1 did not finish a claimed band (in place) */
    unsigned int in_place;                   /* 1: core 1 ran its bands in the plane */
};

/* The latest traversals, newest at runs % 16: in place, 10 ms ticks from
 * submission to the plane's final clean, core 1's bands, CPU0's stolen bands. */
#define X70_PLANE_BANDS_RECORDS 16u
extern volatile unsigned int x70_plane_bands_runs;
extern volatile unsigned int x70_plane_bands_record[X70_PLANE_BANDS_RECORDS][4];

/* The core-1 job; pass it to FM_CoreJobs_submit through x70_plane_bands_run. */
unsigned int x70_plane_bands_job(unsigned int payload, unsigned char length);

/* 1 where the copy scheme's cores meet: core 1 claims bands from the top,
 * CPU0 takes unclaimed ones from the boundary down instead of waiting out a
 * fixed half. 0 by default; plane-bands/meet (X30) returns 1. */
int x70_plane_bands_meet_enabled(void);

/* CPU0. `plane` is the cached alias, word-aligned; stride a multiple of 4;
 * row_bytes (1..stride) the bytes of each row the pass changes. Returns 0,
 * or -22 for an invalid geometry or tile (nothing is written). The copy scheme needs
 * the buffers; in place does not. */
int x70_plane_bands_run(const struct x70_plane_bands *, unsigned char *plane, unsigned int stride,
                        unsigned int row_bytes, unsigned int height, struct x70_plane_bands_result *);

#endif
