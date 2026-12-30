/* The list the EXR II defect unit reads, one per sensor strip.
 *
 * The stock CorrectDefect format (checked against a factory dump): 34-bit little-endian records, x (13 bits,
 * within the strip) | site class (3 bits) << 13 | y (12 bits) << 17 | site
 * flag << 33, attribute bits 30..32 zero, sorted by (x, y), each strip padded
 * to 64 bits. The sensor is read as two strips split at `seam` (cfgdata
 * 0x2906, 3660): strip 1 holds x <= seam + 13, strip 2 holds x >= seam + 2
 * (stored as x - seam); pixels in seam+2..seam+13 are in both, as in the
 * factory lists. */
#ifndef DEFECT_STRIPS_H
#define DEFECT_STRIPS_H

#include "../../include/fm_development_defects.h"

/* The area the factory lists use. */
#define DEFECT_X_MIN 4
#define DEFECT_X_MAX 4931
#define DEFECT_Y_MIN 4
#define DEFECT_Y_MAX 3291
#define DEFECT_SEAM_MIN 2048
#define DEFECT_SEAM_MAX 4096
#define DEFECT_STRIP1_PAST_SEAM 13      /* strip 1 ends at seam + 13 */
#define DEFECT_STRIP2_FROM_SEAM 2       /* strip 2 starts at seam + 2 */
#define DEFECT_STRIP_MAX 1024           /* entries per strip */
/* 32-bit words per strip: 1024 records x 34 bits, rounded to 64 bits. */
#define DEFECT_STRIP_WORDS ((DEFECT_STRIP_MAX * 34 + 63) / 64 * 2)

/* The (site class, site flag) the factory lists give the pixel at (x, y). */
void defect_site(int x, int y, unsigned int *site_class, unsigned int *site_flag);
/* Split sorted unique keys at seam and pack both strips (DEFECT_STRIP_WORDS
 * each, fully rewritten). */
enum FM_DefectStatus defect_pack(const unsigned int *keys, int count, int seam, unsigned int *strip1,
                                 unsigned int *strip2, struct FM_DefectCounts *counts);

#endif
