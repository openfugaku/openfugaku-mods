/* The glow light (glow.c): where the light comes from, how far it spreads and its color, for lib/halation's
 * compositor (x70_halo_composite) to add. It draws every color and size, SOURCE and ULTRA included, and three
 * strengths. A body selects it in place of the library's own light (x70_halation_light.h). */
#ifndef X70_HALATION_GLOW_H
#define X70_HALATION_GLOW_H
#include "x70_halation.h"
#include "x70_halation_setting.h"

#define X70_HALO_GLOW_GRADES 3u                 /* WEAK, MEDIUM, STRONG */
#define X70_HALO_GLOW_MASK_STEPS 8u

/* One shot's state, the caller's (a library owns no writable data). */
struct x70_halo_glow {
    unsigned int columns, rows, cell, color, size, grade;
    int threshold;
    unsigned short ramp[256];           /* by luma: the light's rise from the threshold to white */
};
#define X70_HALO_GLOW_STATE_WORDS 136u  /* x70_halo_light_glow's state */

/* The compositor's table (every look has the same one). Returns 0. */
int x70_halo_glow_prepare(struct x70_halo_tables *);
/* One shot, in order: Begin (config.reduction set, workspace bound), Rows over 0..height in contiguous ranges, Mask
 * for each step, then x70_halo_composite. strength, color and size are the settings' values (ULTRA develops as STRONG);
 * -22 for one it does not have or cells over the workspace's capacity. Mask leaves the light in plane[2] and each
 * cell's color in plane[1] (Cb) and plane[3] (Cr); it returns the lit cells (0: nothing to add, the rest of the steps
 * are not needed). */
int x70_halo_glow_begin(struct x70_halo_glow *, const struct x70_halo_raster *, const struct x70_halo_tables *,
                        const struct x70_halo_workspace *, unsigned int strength, unsigned int color, unsigned int size);
void x70_halo_glow_rows(const struct x70_halo_glow *, const struct x70_halo_raster *, const struct x70_halo_workspace *,
                        unsigned int first, unsigned int end);
int x70_halo_glow_mask(const struct x70_halo_glow *, const struct x70_halo_workspace *, unsigned int step);
#endif
