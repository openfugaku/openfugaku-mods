/* A halation light: the stages that make the light map lib/halation's compositor adds (x70_halo_composite). A body
 * selects one. The library's own light (x70_halo_light_own: extraction, x70_halo_mask_step) draws X70_HALO_COLORS
 * colors and X70_HALO_SIZES sizes; the glow (x70_halo_light_glow, glow.c) draws them all, SOURCE and ULTRA too.
 * In order, for one shot: prepare (when the tables are not ready for the look), begin, rows over 0..height in
 * contiguous ranges, mask for each step (a negative result is an error), then the compositor. */
#ifndef X70_HALATION_LIGHT_H
#define X70_HALATION_LIGHT_H
#include "x70_halation.h"

/* A light's state for one shot is the caller's (state_words words, word-aligned; a library owns no writable data). */
struct x70_halo_light {
    /* The tables for a look and a frame width: 0, or -22. */
    int (*prepare)(struct x70_halo_tables *, unsigned int strength, unsigned int color, unsigned int size,
                   unsigned int width);
    /* config.reduction and config.scale set; 0, or -22. */
    int (*begin)(unsigned int *state, const struct x70_halo_raster *, const struct x70_halo_tables *,
                 const struct x70_halo_workspace *, unsigned int strength, unsigned int color, unsigned int size,
                 unsigned int *accumulators);
    void (*rows)(const unsigned int *state, const struct x70_halo_raster *, const struct x70_halo_tables *,
                 const struct x70_halo_workspace *, unsigned int first, unsigned int end, unsigned int *accumulators);
    /* The lit cells after the last step. */
    int (*mask)(const unsigned int *state, const struct x70_halo_raster *, const struct x70_halo_tables *,
                const struct x70_halo_workspace *, unsigned int step);
    unsigned short state_words;
    unsigned char mask_steps;
    unsigned char dark_ends;            /* a step that lights nothing ends the steps: nothing to add */
    unsigned char one_table;            /* every look has the same tables: prepared once */
    unsigned char colors, sizes;        /* how many it draws (x70_halo_color, x70_halo_size) */
};

extern const struct x70_halo_light x70_halo_light_own, x70_halo_light_glow;
#endif
