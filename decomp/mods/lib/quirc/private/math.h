#ifndef FM_QUIRC_MATH_H
#define FM_QUIRC_MATH_H

/* Quirc computes square roots of squared pixel distances, rounded pixel
 * coordinates, and absolute differences in finder-pattern geometry. */
double FM_Quirc_sqrt(double value);
double FM_Quirc_rint(double value);

#define sqrt FM_Quirc_sqrt
#define rint FM_Quirc_rint
static inline double fabs(double value) { return value < 0 ? -value : value; }

#endif
