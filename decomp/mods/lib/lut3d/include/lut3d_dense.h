#ifndef LUT3D_DENSE_H
#define LUT3D_DENSE_H

/* Compile-time table geometry for the ARM row loops. Each index is the top
 * bits of the unsigned input code. Y is the fastest axis, then Cb, then Cr. */
#ifndef LUT3D_DENSE_Y_BITS
#define LUT3D_DENSE_Y_BITS 6
#endif
#ifndef LUT3D_DENSE_CB_BITS
#define LUT3D_DENSE_CB_BITS 6
#endif
#ifndef LUT3D_DENSE_CR_BITS
#define LUT3D_DENSE_CR_BITS 5
#endif
#if LUT3D_DENSE_Y_BITS < 1 || LUT3D_DENSE_Y_BITS > 8 || \
    LUT3D_DENSE_CB_BITS < 1 || LUT3D_DENSE_CB_BITS > 8 || \
    LUT3D_DENSE_CR_BITS < 1 || LUT3D_DENSE_CR_BITS > 8
#error "Dense table axes require 1 to 8 bits per input code"
#endif

#ifndef __ASSEMBLER__
#include "lut3d.h"

#define LUT3D_DENSE_ENTRIES (1u << (LUT3D_DENSE_Y_BITS + LUT3D_DENSE_CB_BITS + LUT3D_DENSE_CR_BITS))

/* Fill LUT3D_DENSE_ENTRIES words with signed two's-complement deltas in
 * Y, Y, Cb, Cr byte order. Sample the one-word 17³ lookup at nearest rounding
 * at the upper integer midpoint of each cell (start + width/2). */
void FM_Lut3dDenseExpand(unsigned int *table, const struct lut3d_rgb *lut);

/* Transform [words, end) in place. Mean uses floor((Y0 + Y1)/2) for the
 * lookup and adds that delta to each original Y. Pair looks up Y separately
 * and shares floor((delta0 + delta1)/2) for each chroma lane. */
void FM_Lut3dDenseMean(const unsigned int *table, unsigned int *words, const unsigned int *end);
void FM_Lut3dDensePair(const unsigned int *table, unsigned int *words, const unsigned int *end);

/* Internal: return the packed, unsaturated signed change for a single word. */
unsigned int FM_Lut3dSampleWord(const struct lut3d_rgb *lut, unsigned int word);

#endif /* !__ASSEMBLER__ */
#endif
