#ifndef FM_HALATION_LANES_H
#define FM_HALATION_LANES_H

#include "fm_row_crew.h"
#include "x70_halation.h"

/* HALATION's passes over one picture, shared out between up to FM_HALO_LANES processors that see one another's
 * writes. The picture is the plain passes' (x70_halo_extract, x70_halo_mask, x70_halo_composite), byte for byte,
 * whatever the crew and however it shares the rows out:
 *
 *   extract    a lane takes a row of cells: its own accumulators, its own row of planes 0 and 1;
 *   mask       the source (rows of cells, small maps on the caller), then the three spreads (one each)
 *              and the light (rows of cells);
 *   composite  a lane takes a tile row: its pixel rows belong to no other tile row.
 *
 * The two pixel loops are arch/arm32/lanes.S. Everything lies in one block the caller lends: no static storage. */

#define FM_HALO_LANES 4u
#define FM_HALO_LANES_ALIGN 256u

struct FM_HaloLight {
    const unsigned char *added;     /* the add table turned round: [light code][Y] */
    unsigned int *dither;           /* 256 bytes on a 256-byte boundary */
};

struct FM_HaloLane {
    struct FM_HaloLight light;
    unsigned int *accumulators;     /* 2 x columns */
    void *setup;                    /* the tile set-up's constants */
    unsigned char *copy;            /* check: a tile row's pixels for the plain loop */
    unsigned int lit;               /* tiles written */
    unsigned int *from, *to;        /* the lit tiles of a tile row: the ends of their first pixel row */
    unsigned int bad;               /* check: bytes that differed (the plain ones are in the picture) */
};

struct FM_HaloLanes {
    struct x70_halo_raster raster;
    const struct x70_halo_tables *tables;
    struct x70_halo_workspace workspace;            /* plane[2]: the cell light, after FM_HaloLanes_mask */
    unsigned short *core, *halo_temporary, *core_temporary;
    unsigned int *spread_columns[3];
    struct x70_halo_spreads spreads;
    unsigned int columns, rows;                     /* cells */
    unsigned int checking;
    /* Called by a lane for what it may have changed of each pixel row, before it takes other rows (cache maintenance;
     * 0: none). */
    void (*written)(void *row, unsigned int bytes);
    struct FM_HaloLane lane[FM_HALO_LANES];
};

/* The block's size, 0 for a picture the engine does not take. With `check` composite also runs the plain loop on a
 * copy of each tile row, counts the bytes that differ and keeps the plain ones. */
unsigned int FM_HaloLanes_bytes(const struct x70_halo_raster *, const struct x70_halo_tables *, int check);

/* Lays the block out (FM_HALO_LANES_ALIGN; its first bytes are the returned struct). The tables' config names the
 * cells and scale. 0: the picture, the tables or the block are refused, and nothing was written outside the block. */
struct FM_HaloLanes *FM_HaloLanes_open(const struct x70_halo_raster *, const struct x70_halo_tables *, void *block,
    unsigned int bytes, int check, void (*written)(void *row, unsigned int bytes));

/* The passes, in this order. extract, spread and composite give 0 when the crew did not finish. */
int FM_HaloLanes_extract(struct FM_HaloLanes *, const struct FM_RowCrew *);
/* The source, its small maps on the calling processor (without FM_HALATION_EVEN all of it): 0 when nothing can glow (the light is
 * all 0, no spread or light is due), -1 when the crew did not finish. */
int FM_HaloLanes_source(struct FM_HaloLanes *, const struct FM_RowCrew *);
int FM_HaloLanes_spread(struct FM_HaloLanes *, const struct FM_RowCrew *);
/* The lit cells, or -1 when the crew did not finish. */
int FM_HaloLanes_light(struct FM_HaloLanes *, const struct FM_RowCrew *);
/* Tile rows first up to end, of rows + 1. */
int FM_HaloLanes_composite(struct FM_HaloLanes *, const struct FM_RowCrew *, unsigned int first, unsigned int end);

/* The same, but tile row `first` only from its tile `column` on. */
int FM_HaloLanes_compositeFrom(struct FM_HaloLanes *, const struct FM_RowCrew *, unsigned int first, unsigned int column,
    unsigned int end);

/* A lit tile's start values, for another engine that draws it: the walks of the light and of the color at the tile's left
 * edge, before `skip` pairs are left out. */
struct FM_HaloTileStart {
    int light[4][4];                /* down the rows; along a row, the cubic's differences */
    int cb, cb_step, cr, cr_step, cb_down, cb_step_down, cr_down, cr_step_down;
    unsigned int x, rows, skip, carry, dither_x, dither_y, none[2];     /* x in pixels; carry: three shifts, a byte each */
};
/* The lit tiles of tile row `row`, left to right, for lane `lane` of the block's crew: at most columns + 1. Their number.
 * Nothing is drawn. */
unsigned int FM_HaloLanes_tiles(const struct FM_HaloLanes *, unsigned int lane, unsigned int row, struct FM_HaloTileStart *out);

/* Check: cells whose light is not `plain`'s, and the bytes composite has found different so far. */
unsigned int FM_HaloLanes_lightDiffers(const struct FM_HaloLanes *, const unsigned short *plain);
unsigned int FM_HaloLanes_bad(const struct FM_HaloLanes *);

#endif
