#ifndef FM_HALATION_DISC_H
#define FM_HALATION_DISC_H

#include "x70_halation.h"

/* Packed Y0 Y1 Cb Cr, full range. Analysis reads but never modifies the
 * raster. Supply a separate 4-byte-aligned workspace until the final band.
 * Tier 1, 2, 3 selects red light, medium, strong. A negative result rejects
 * the inputs. Zero means that no cell exceeded the exposure threshold. */
unsigned int FM_Disc_bytes(unsigned int width, unsigned int height);
int FM_Disc_analyze(const struct x70_halo_raster *frame, unsigned int tier,
                    void *scratch, unsigned int bytes);
/* Apply once to each disjoint band of the same picture after analysis. */
void FM_Disc_render(const struct x70_halo_raster *frame, const void *scratch,
                    unsigned int top, unsigned int rows);

#endif
