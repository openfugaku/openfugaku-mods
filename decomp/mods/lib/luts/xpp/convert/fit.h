#ifndef FM_LUT_CONVERT_FIT_H
#define FM_LUT_CONVERT_FIT_H

#include <stdint.h>

#include "fit_data.generated.h"

#define FM_LUT_COLOR_PARAMETERS (6 + 3 * FM_LUT_COLOR_POINTS)
#define FM_LUT_COLOR_NORMAL_ENTRIES (FM_LUT_COLOR_PARAMETERS * (FM_LUT_COLOR_PARAMETERS + 1) / 2)

/* Sparse Bernstein basis. Return the first of four consecutive coefficients
 * and fill their numerators with denominator FM_LUT_PHASES cubed. */
unsigned int FM_LutFit_basis(unsigned int code, uint32_t weights[4]);
unsigned int FM_LutFit_curveCode(unsigned int code, const uint16_t points[FM_LUT_COLOR_POINTS]);

/* Clear before collecting a new fit. Accumulate one row at a time, then begin
 * the constrained solve. One Solve call performs at most one QP iteration.
 * Return 1 when the quantized points are ready, 0 to continue, -1 on failure. */
struct FM_LutCurveFit {
    double normal[FM_LUT_COLOR_POINTS][4];
    double rhs[FM_LUT_COLOR_POINTS];
    double points[FM_LUT_COLOR_POINTS];
    uint32_t active;
    unsigned int iterations;
};

void FM_LutFit_curveRow(struct FM_LutCurveFit *fit, unsigned int code, double target);
void FM_LutFit_curveBegin(struct FM_LutCurveFit *fit);
int FM_LutFit_curveSolve(struct FM_LutCurveFit *fit, uint16_t points[FM_LUT_COLOR_POINTS]);

void FM_LutFit_lab(const double rgb[3], double lab[3]);
/* Transfer-math helpers for positive normal inputs; pow also accepts zero. */
double FM_LutFit_log10(double value);
double FM_LutFit_pow(double base, double exponent);

struct FM_LutColorModel {
    double base[3][3];
    double x[FM_LUT_COLOR_PARAMETERS];
    unsigned int channels;
};

/* The objective is the sum of squared Lab errors, using 3 * rows residuals.
 * Zero the equations before starting each outer iteration. */
struct FM_LutColorFit {
    double normal[FM_LUT_COLOR_NORMAL_ENTRIES];
    double rhs[FM_LUT_COLOR_PARAMETERS];
    unsigned int rows;
};

void FM_LutFit_colorInit(struct FM_LutColorModel *model, const int16_t basis[9],
                         const uint16_t shared[FM_LUT_COLOR_POINTS]);
void FM_LutFit_colorExpand(struct FM_LutColorModel *model);
void FM_LutFit_colorRender(const struct FM_LutColorModel *model, const double address[3], double rgb[3]);
double FM_LutFit_colorRow(struct FM_LutColorFit *fit, const struct FM_LutColorModel *model,
                          const double address[3], const double target_lab[3]);
/* Destroy the accumulated normal equations. Return 0 if the solve failed. */
int FM_LutFit_colorSolve(struct FM_LutColorFit *fit, const struct FM_LutColorModel *model,
                         double damping, double direction[FM_LUT_COLOR_PARAMETERS]);
/* Return 0 if the candidate violates the determinant constraint. */
int FM_LutFit_colorProject(struct FM_LutColorModel *candidate, const struct FM_LutColorModel *model,
                           const double direction[FM_LUT_COLOR_PARAMETERS], double fraction);
void FM_LutFit_colorQuantize(const struct FM_LutColorModel *model, int16_t matrix[9],
                             uint16_t points[3][FM_LUT_COLOR_POINTS]);

#endif
