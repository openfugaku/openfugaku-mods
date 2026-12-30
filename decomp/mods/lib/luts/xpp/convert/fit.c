#include "fit.h"

#include <string.h>

#define BASIS_DIVISOR (FM_LUT_PHASES * FM_LUT_PHASES * FM_LUT_PHASES)
#define CURVE_END (FM_LUT_COLOR_POINTS - 1)
#define MAX_ACTIVE_ITERATIONS 500

static double FM_clip(double x, double low, double high)
{
    if (x < low)
        return low;
    return x > high ? high : x;
}

static unsigned int FM_basisPhase(unsigned int code, unsigned int *phase, unsigned int *step)
{
    static const unsigned char widths[] = FM_LUT_CURVE_WIDTHS;
    unsigned int segment = 0, width = 16u << widths[0];
    while (code >= width) {
        code -= width;
        width = 16u << widths[++segment];
    }

    /* Both the native span and the phase count are powers of two. */
    *phase = (code * FM_LUT_PHASES) >> (4 + widths[segment]);
    /* Widths can exceed the phase count. Use the actual floor change at
     * the next address (including the current segment's endpoint). */
    *step = (((code + 1) * FM_LUT_PHASES) >> (4 + widths[segment])) - *phase;
    return 3 * segment;
}

static void FM_basisWeights(unsigned int t, uint32_t weights[4])
{
    unsigned int u = FM_LUT_PHASES - t;
    weights[0] = u * u * u;
    weights[1] = 3 * u * u * t;
    weights[2] = 3 * u * t * t;
    weights[3] = t * t * t;
}

unsigned int FM_LutFit_basis(unsigned int code, uint32_t weights[4])
{
    unsigned int phase, step;
    unsigned int at = FM_basisPhase(code, &phase, &step);
    FM_basisWeights(phase, weights);
    return at;
}

unsigned int FM_LutFit_curveCode(unsigned int code, const uint16_t points[FM_LUT_COLOR_POINTS])
{
    uint32_t weights[4];
    unsigned int start = FM_LutFit_basis(code, weights);
    uint64_t value = BASIS_DIVISOR / 2;
    for (unsigned int i = 0; i < 4; ++i)
        value += (uint64_t)weights[i] * points[start + i];
    return (unsigned int)(value / BASIS_DIVISOR);
}

void FM_LutFit_curveRow(struct FM_LutCurveFit *fit, unsigned int code, double target)
{
    uint32_t numerators[4];
    unsigned int start = FM_LutFit_basis(code, numerators);
    double weights[4];
    for (unsigned int i = 0; i < 4; ++i)
        weights[i] = numerators[i] * (1.0 / BASIS_DIVISOR);

    for (unsigned int i = 0; i < 4; ++i) {
        double weight = weights[i] * (1.0 / FM_LUT_NATIVE_CODES);
        fit->rhs[start + i] += weight * target;
        for (unsigned int j = 0; j <= i; ++j)
            fit->normal[start + i][i - j] += weight * weights[j];
    }
}

/* Banded Cholesky. Keep only the diagonal and three lower diagonals.
 * Collapsing adjacent points to a group never expands this bandwidth. */
static void FM_curveLinearSolve(double matrix[FM_LUT_COLOR_POINTS][4],
                                double rhs[FM_LUT_COLOR_POINTS], unsigned int count)
{
    for (unsigned int i = 0; i < count; ++i) {
        unsigned int first = i > 3 ? i - 3 : 0;
        for (unsigned int j = first; j < i; ++j) {
            double value = matrix[i][i - j];
            for (unsigned int k = first; k < j; ++k)
                value -= matrix[i][i - k] * matrix[j][j - k];
            matrix[i][i - j] = value / matrix[j][0];
        }
        double pivot = matrix[i][0];
        for (unsigned int k = first; k < i; ++k) {
            double value = matrix[i][i - k];
            pivot -= value * value;
            rhs[i] -= value * rhs[k];
        }
        matrix[i][0] = __builtin_sqrt(pivot);
        rhs[i] /= matrix[i][0];
    }
    for (unsigned int i = count; i-- > 0;) {
        for (unsigned int j = i + 1; j < count && j <= i + 3; ++j)
            rhs[i] -= matrix[j][j - i] * rhs[j];
        rhs[i] /= matrix[i][0];
    }
}

static void FM_curveCandidate(const struct FM_LutCurveFit *fit, double candidate[FM_LUT_COLOR_POINTS])
{
    double normal[FM_LUT_COLOR_POINTS][4] = { {0} };
    double rhs[FM_LUT_COLOR_POINTS] = { 0 };
    unsigned int group[FM_LUT_COLOR_POINTS];
    unsigned int last = 0;
    const unsigned int lower = fit->active & 1;
    const unsigned int upper = (fit->active >> FM_LUT_COLOR_POINTS) & 1;
    group[0] = 0;
    for (unsigned int i = 1; i < FM_LUT_COLOR_POINTS; ++i) {
        last += !(fit->active & (1u << i));
        group[i] = last;
    }

    for (unsigned int i = 0; i < FM_LUT_COLOR_POINTS; ++i) {
        unsigned int g = group[i];
        rhs[g] += fit->rhs[i];
        unsigned int first = i > 3 ? i - 3 : 0;
        for (unsigned int j = first; j <= i; ++j) {
            unsigned int h = group[j];
            double v = fit->normal[i][i - j];
            if (upper && g == last && h != last)
                rhs[h] -= v;
            normal[g][g - h] += (g == h && i != j) ? 2 * v : v;
        }
    }

    if (last + 1 > lower + upper)
        FM_curveLinearSolve(normal + lower, rhs + lower, last + 1 - lower - upper);
    if (lower)
        rhs[0] = 0;
    if (upper)
        rhs[last] = 1;
    for (unsigned int i = 0; i < FM_LUT_COLOR_POINTS; ++i)
        candidate[i] = rhs[group[i]];
}

void FM_LutFit_curveBegin(struct FM_LutCurveFit *fit)
{
    /* A tiny ridge picks the minimum-norm solution when some codes were
     * never trained. It is smaller than the host optimizer's fit tolerance. */
    for (unsigned int i = 0; i < FM_LUT_COLOR_POINTS; ++i)
        fit->normal[i][0] += 1e-12;
    fit->active = 0;
    fit->iterations = 0;
    FM_curveCandidate(fit, fit->points);

    double previous = 0;
    for (unsigned int i = 0; i < FM_LUT_COLOR_POINTS; ++i) {
        fit->points[i] = FM_clip(fit->points[i], previous, 1);
        if (fit->points[i] == previous)
            fit->active |= 1u << i;
        previous = fit->points[i];
    }
    if (previous == 1)
        fit->active |= 1u << FM_LUT_COLOR_POINTS;
}

static double FM_curveGap(const double points[FM_LUT_COLOR_POINTS], unsigned int constraint)
{
    if (constraint == FM_LUT_COLOR_POINTS)
        return 1 - points[CURVE_END];
    if (constraint == 0)
        return points[0];
    return points[constraint] - points[constraint - 1];
}

/* g = A^T lambda. Within a group g[i] = lambda[i] - lambda[i+1].
 * One group's free side has multiplier 0, which anchors its recurrence. */
static int FM_curveNegativeMultiplier(const struct FM_LutCurveFit *fit)
{
    double gradient[FM_LUT_COLOR_POINTS];
    double minimum = -1e-10;
    int remove = -1;
    for (unsigned int i = 0; i < FM_LUT_COLOR_POINTS; ++i)
        gradient[i] = fit->normal[i][0] * fit->points[i] - fit->rhs[i];

    for (unsigned int i = 1; i < FM_LUT_COLOR_POINTS; ++i)
        for (unsigned int d = 1; d <= i && d <= 3; ++d) {
            double entry = fit->normal[i][d];
            gradient[i] += entry * fit->points[i - d];
            gradient[i - d] += entry * fit->points[i];
        }

    unsigned int i = 0;
    double lambda = 0;
    if (fit->active & 1) {
        /* The first group is pinned to 0; accumulate from its free side. */
        while (fit->active & (1u << (i + 1)))
            ++i;
        for (unsigned int j = i + 1; j-- > 0;) {
            lambda += gradient[j];
            if (lambda < minimum) {
                minimum = lambda;
                remove = (int)j;
            }
        }
        ++i;
        lambda = 0;
    }
    for (; i < FM_LUT_COLOR_POINTS; ++i) {
        if (fit->active & (1u << (i + 1))) {
            lambda -= gradient[i];
            if (lambda < minimum) {
                minimum = lambda;
                remove = (int)i + 1;
            }
        } else {
            lambda = 0;
        }
    }
    return remove;
}

int FM_LutFit_curveSolve(struct FM_LutCurveFit *fit, uint16_t points[FM_LUT_COLOR_POINTS])
{
    double candidate[FM_LUT_COLOR_POINTS];
    if (++fit->iterations > MAX_ACTIVE_ITERATIONS)
        return -1;

    FM_curveCandidate(fit, candidate);
    double fraction = 1;
    int block = -1;
    for (unsigned int i = 0; i <= FM_LUT_COLOR_POINTS; ++i) {
        if (fit->active & (1u << i))
            continue;
        double end = FM_curveGap(candidate, i);
        if (end < 0) {
            double start = FM_curveGap(fit->points, i);
            double f = start > 0 ? start / (start - end) : 0;
            if (f < fraction) {
                fraction = f;
                block = (int)i;
            }
        }
    }

    if (block >= 0) {
        for (unsigned int i = 0; i < FM_LUT_COLOR_POINTS; ++i)
            fit->points[i] += fraction * (candidate[i] - fit->points[i]);
        fit->active |= 1u << block;
        return 0;
    }

    memcpy(fit->points, candidate, sizeof candidate);
    int remove = FM_curveNegativeMultiplier(fit);
    if (remove >= 0) {
        fit->active &= ~(1u << remove);
        return 0;
    }

    for (unsigned int i = 0; i < FM_LUT_COLOR_POINTS; ++i)
        points[i] = (uint16_t)(candidate[i] * FM_LUT_MAX_Y + .5);
    return 1;
}

/* Least-squares polynomials on [1,2], centered at 1.5. Inputs to the two
 * power branches below have binary exponents -7..0. Maximum absolute
 * approximation errors on [1,2] are 7.8e-12 and 4e-13, respectively. Using a
 * bounded power keeps the firmware implementation independent of libm. */
static const double FM_cube_root[13] = {
    1.1447142425531154, .25438094275221262, -.056529098307714812, .020936707560266946,
    -.0093052074426625588, .0045490601242403469, -.0023586979013041037, .001275153854375131,
    -.00070902137864900831, .00038721672486567585, -.00022147607893941153,
    .00018138847458777462, -.00011062398713242988
};

static const double FM_srgb_power[13] = {
    2.6461778006805052, 4.2338844810868261, 1.975812757845435, .17562780093411182,
    -.017562780339490013, .0037467184246303574, -.00108238086307796, .00037121848860238428,
    -.00014233670809183846, .000058228176395176635, -.000025485018614297181,
    .000014465337928302531, -.000007099779030853659
};

static inline double FM_labPower(double x, const double poly[13], const double scale[8])
{
    union { double x; uint64_t bits; } number = { .x = x };
    unsigned int exponent = (unsigned int)(number.bits >> 52) - (1023 - 7);
    if (exponent >= 8)
        return __builtin_nan("");
    number.bits = (number.bits & UINT64_C(0xfffffffffffff)) | UINT64_C(0x3ff0000000000000);
    double t = number.x - 1.5;
    double t2 = t * t;
    double p0 = poly[0] + t * poly[1], p1 = poly[2] + t * poly[3];
    double p2 = poly[4] + t * poly[5], p3 = poly[6] + t * poly[7];
    double p4 = poly[8] + t * poly[9], p5 = poly[10] + t * poly[11];
    return scale[exponent] *
        (p0 + t2 * (p1 + t2 * (p2 + t2 * (p3 + t2 * (p4 + t2 * (p5 + t2 * poly[12]))))));
}

static inline double FM_decodeSrgb(double x)
{
    static const double scale[] = {
        .0000087638729476702456, .000046255998733837877, .000244140625, .0012885819441141549,
        .0068011762757509732, .035896823593657347, .18946457081379978, 1
    };
    return x <= .04045 ? x * (1.0 / 12.92) : FM_labPower((x + .055) * (1.0 / 1.055), FM_srgb_power, scale);
}

static inline double FM_labCurve(double x)
{
    static const double scale[] = {
        .19842513149602498, .25, .3149802624737183, .3968502629920499,
        .5, .6299605249474366, .79370052598409979, 1
    };
    return x <= (6.0 / 29) * (6.0 / 29) * (6.0 / 29)
        ? x * (841.0 / 108) + (4.0 / 29) : FM_labPower(x, FM_cube_root, scale);
}

static const float FM_xyz[3][3] = FM_LUT_XYZ709_ROWS;

static void FM_labVector(double lab[3], const double f[3])
{
    lab[0] = 116 * f[1] - 16;
    lab[1] = 500 * (f[0] - f[1]);
    lab[2] = 200 * (f[1] - f[2]);
}

static void FM_labAndDerivative(const double rgb[3], double lab[3], double (*derivative)[3])
{
    double linear[3], xyz[3], f[3];
    for (unsigned int c = 0; c < 3; ++c)
        linear[c] = FM_decodeSrgb(rgb[c]);
    for (unsigned int k = 0; k < 3; ++k) {
        xyz[k] = FM_xyz[k][0] * linear[0] + FM_xyz[k][1] * linear[1] + FM_xyz[k][2] * linear[2];
        f[k] = FM_labCurve(xyz[k]);
    }
    FM_labVector(lab, f);
    if (!derivative)
        return;

    /* Use the same one-sided, 1e-5 perturbation as the host. A perturbation
     * changes only one sRGB transfer and adds one column of the XYZ matrix. */
    for (unsigned int c = 0; c < 3; ++c) {
        double increment = FM_decodeSrgb(rgb[c] + 1e-5) - linear[c];
        for (unsigned int k = 0; k < 3; ++k)
            derivative[c][k] = (FM_labCurve(xyz[k] + FM_xyz[k][c] * increment) - f[k]) * 1e5;
        double df0 = derivative[c][0], df1 = derivative[c][1], df2 = derivative[c][2];
        derivative[c][0] = 116 * df1;
        derivative[c][1] = 500 * (df0 - df1);
        derivative[c][2] = 200 * (df1 - df2);
    }
}

void FM_LutFit_lab(const double rgb[3], double lab[3])
{
    FM_labAndDerivative(rgb, lab, 0);
}

static void FM_matrix(const struct FM_LutColorModel *model, double matrix[3][3])
{
    for (unsigned int c = 0; c < 3; ++c) {
        matrix[c][0] = model->base[c][0] + model->x[c * 2];
        matrix[c][1] = model->base[c][1] + model->x[c * 2 + 1];
        matrix[c][2] = model->base[c][2] - (model->x[c * 2] + model->x[c * 2 + 1]);
    }
}

void FM_LutFit_colorInit(struct FM_LutColorModel *model, const int16_t basis[9],
                         const uint16_t shared[FM_LUT_COLOR_POINTS])
{
    memset(model, 0, sizeof *model);
    model->channels = 1;
    for (unsigned int c = 0; c < 3; ++c)
        for (unsigned int i = 0; i < 3; ++i)
            model->base[c][i] = basis[c * 3 + i] * (1.0 / 1024);
    for (unsigned int i = 0; i < FM_LUT_COLOR_POINTS; ++i)
        model->x[6 + i] = shared[i] * (1.0 / FM_LUT_MAX_Y);
}

void FM_LutFit_colorExpand(struct FM_LutColorModel *model)
{
    for (unsigned int i = 0; i < FM_LUT_COLOR_POINTS; ++i) {
        model->x[6 + FM_LUT_COLOR_POINTS + i] = model->x[6 + i];
        model->x[6 + 2 * FM_LUT_COLOR_POINTS + i] = model->x[6 + i];
    }
    model->channels = 3;
}

struct FM_lut_color_row {
    unsigned int first;
    double weights[4];
    double slope;
};

static void FM_smoothRgb(const struct FM_LutColorModel *model, const double address[3],
                         double rgb[3], struct FM_lut_color_row rows[3])
{
    double matrix[3][3];
    FM_matrix(model, matrix);
    for (unsigned int c = 0; c < 3; ++c) {
        double z = address[0] * matrix[c][0] + address[1] * matrix[c][1] + address[2] * matrix[c][2];
        double pos = FM_clip(z, 0, 1) * (FM_LUT_NATIVE_CODES - 1);
        unsigned int low = (unsigned int)pos;
        if (low >= FM_LUT_NATIVE_CODES - 1)
            low = FM_LUT_NATIVE_CODES - 2;
        uint32_t weights0[4], weights1[4];
        unsigned int phase, step;
        unsigned int at = FM_basisPhase(low, &phase, &step);
        FM_basisWeights(phase, weights0);
        /* The next segment shares this endpoint. Evaluating it at phase
         * 512 avoids a second search and still uses these four columns. */
        FM_basisWeights(phase + step, weights1);
        unsigned int first = 6 + at + (model->channels == 3 ? c * FM_LUT_COLOR_POINTS : 0);
        double fraction = pos - low;
        double rendered = 0, slope = 0;
        for (unsigned int i = 0; i < 4; ++i) {
            double a = weights0[i] * (1.0 / BASIS_DIVISOR);
            double b = weights1[i] * (1.0 / BASIS_DIVISOR);
            double weight = a * (1 - fraction) + b * fraction;
            rendered += weight * model->x[first + i];
            if (rows) {
                rows[c].weights[i] = weight;
                slope += (b - a) * model->x[first + i];
            }
        }
        rgb[c] = rendered;
        if (rows) {
            rows[c].first = first;
            rows[c].slope = (z > 0 && z < 1) ? slope * (FM_LUT_NATIVE_CODES - 1) : 0;
        }
    }
}

void FM_LutFit_colorRender(const struct FM_LutColorModel *model, const double address[3], double rgb[3])
{
    FM_smoothRgb(model, address, rgb, 0);
}

static double FM_dot(const double left[3], const double right[3])
{
    return left[0] * right[0] + left[1] * right[1] + left[2] * right[2];
}

static inline unsigned int FM_triangle(unsigned int row)
{
    return row * (row + 1) / 2;
}

/* A dense tile of the lower triangle. Column indices in a block are
 * contiguous. Hoisting its address out of individual cell updates saves a
 * variable triangular index computation and lower/upper branch per cell. */
static void FM_normalColumns2(double *normal, unsigned int row, unsigned int column,
                              const double *left, unsigned int rows, const double right[2], double scale)
{
    for (unsigned int i = 0; i < rows; ++i) {
        double *dst = normal + FM_triangle(row + i) + column;
        double term = left[i] * scale;
        dst[0] += term * right[0];
        dst[1] += term * right[1];
    }
}

static void FM_normalColumns4(double *normal, unsigned int row, unsigned int column,
                              const double left[4], const double right[4], double scale)
{
    for (unsigned int i = 0; i < 4; ++i) {
        double *dst = normal + FM_triangle(row + i) + column;
        double term = left[i] * scale;
        dst[0] += term * right[0];
        dst[1] += term * right[1];
        dst[2] += term * right[2];
        dst[3] += term * right[3];
    }
}

static void FM_normalDiagonal(double *normal, double *rhs, unsigned int start, const double *weights,
                              unsigned int count, double covariance, double gradient)
{
    for (unsigned int i = 0; i < count; ++i) {
        unsigned int row = start + i;
        double *dst = normal + FM_triangle(row) + start;
        double term = weights[i] * covariance;
        rhs[row] += weights[i] * gradient;
        for (unsigned int j = 0; j <= i; ++j)
            dst[j] += term * weights[j];
    }
}

/* Shared curves have four adjacent coefficients spaced at stride three
 * across segment starts. Equal segments share every coefficient, adjacent
 * segments share exactly one, and other segments do not overlap. */
static void FM_normalCurves(double *normal, const struct FM_lut_color_row *row,
                            const struct FM_lut_color_row *column, double covariance)
{
    if (row->first < column->first) {
        const struct FM_lut_color_row *swap = row;
        row = column;
        column = swap;
    }
    unsigned int at = row->first, first = column->first;
    const double *left = row->weights, *right = column->weights;
    if (at == first) {
        for (unsigned int i = 0; i < 4; ++i) {
            double *dst = normal + FM_triangle(at + i) + at;
            double a = left[i] * covariance, b = right[i] * covariance;
            for (unsigned int j = 0; j <= i; ++j)
                dst[j] += a * right[j] + b * left[j];
        }
    } else {
        FM_normalColumns4(normal, at, first, left, right, covariance);
        if (at == first + 3)
            normal[FM_triangle(at) + at] += left[0] * covariance * right[3];
    }
}

double FM_LutFit_colorRow(struct FM_LutColorFit *fit, const struct FM_LutColorModel *model,
                          const double address[3], const double target_lab[3])
{
    double rgb[3], lab[3], derivative[3][3], error[3], offsets[3][2];
    struct FM_lut_color_row rows[3];
    FM_smoothRgb(model, address, rgb, rows);
    FM_labAndDerivative(rgb, lab, derivative);
    for (unsigned int k = 0; k < 3; ++k)
        error[k] = lab[k] - target_lab[k];
    double gap0 = address[0] - address[2], gap1 = address[1] - address[2];
    for (unsigned int c = 0; c < 3; ++c) {
        const struct FM_lut_color_row *row = &rows[c];
        offsets[c][0] = row->slope * gap0;
        offsets[c][1] = row->slope * gap1;
        double covariance = FM_dot(derivative[c], derivative[c]);
        double gradient = -FM_dot(error, derivative[c]);
        FM_normalDiagonal(fit->normal, fit->rhs, 2 * c, offsets[c], 2, covariance, gradient);
        FM_normalDiagonal(fit->normal, fit->rhs, row->first, row->weights, 4, covariance, gradient);
        FM_normalColumns2(fit->normal, row->first, 2 * c, row->weights, 4, offsets[c], covariance);

        for (unsigned int d = 0; d < c; ++d) {
            const struct FM_lut_color_row *column = &rows[d];
            covariance = FM_dot(derivative[c], derivative[d]);
            FM_normalColumns2(fit->normal, 2 * c, 2 * d, offsets[c], 2, offsets[d], covariance);
            FM_normalColumns2(fit->normal, row->first, 2 * d, row->weights, 4, offsets[d], covariance);
            FM_normalColumns2(fit->normal, column->first, 2 * c, column->weights, 4, offsets[c], covariance);
            FM_normalCurves(fit->normal, row, column, covariance);
        }
    }
    ++fit->rows;
    return FM_dot(error, error);
}

int FM_LutFit_colorSolve(struct FM_LutColorFit *fit, const struct FM_LutColorModel *model,
                         double damping, double direction[FM_LUT_COLOR_PARAMETERS])
{
    unsigned int count = 6 + model->channels * FM_LUT_COLOR_POINTS;
    double damping_floor = damping * .1 * 3 * fit->rows;
    if (!fit->rows)
        return 0;
    for (unsigned int i = 0; i < count; ++i) {
        double *row = fit->normal + FM_triangle(i);
        row[i] = row[i] * (1 + damping) + damping_floor;
        double rhs = fit->rhs[i];
        double pivot = row[i];
        for (unsigned int j = 0; j < i; ++j) {
            const double *previous = fit->normal + FM_triangle(j);
            double value = row[j];
            for (unsigned int k = 0; k < j; ++k)
                value -= row[k] * previous[k];
            value /= previous[j];
            row[j] = value;
            pivot -= value * value;
            rhs -= value * direction[j];
        }
        if (!(pivot > 0))
            return 0;
        row[i] = __builtin_sqrt(pivot);
        direction[i] = rhs / row[i];
    }

    for (unsigned int i = count; i-- > 0;) {
        double rhs = direction[i];
        for (unsigned int j = i + 1; j < count; ++j)
            rhs -= fit->normal[FM_triangle(j) + i] * direction[j];
        direction[i] = rhs / fit->normal[FM_triangle(i) + i];
    }
    return 1;
}

int FM_LutFit_colorProject(struct FM_LutColorModel *candidate, const struct FM_LutColorModel *model,
                           const double direction[FM_LUT_COLOR_PARAMETERS], double fraction)
{
    *candidate = *model;
    for (unsigned int i = 0; i < 6; ++i)
        candidate->x[i] = FM_clip(model->x[i] + fraction * direction[i], -.7, .7);
    double m[3][3];
    FM_matrix(candidate, m);
    double determinant = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1])
                       - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0])
                       + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
    if (!(determinant >= .1))
        return 0;
    for (unsigned int c = 0; c < model->channels; ++c) {
        double previous = 0;
        for (unsigned int i = 0; i < FM_LUT_COLOR_POINTS; ++i) {
            unsigned int k = 6 + c * FM_LUT_COLOR_POINTS + i;
            previous = FM_clip(model->x[k] + fraction * direction[k], previous, 1);
            candidate->x[k] = previous;
        }
    }
    return 1;
}

void FM_LutFit_colorQuantize(const struct FM_LutColorModel *model, int16_t matrix[9],
                             uint16_t points[3][FM_LUT_COLOR_POINTS])
{
    double m[3][3];
    FM_matrix(model, m);
    for (unsigned int c = 0; c < 3; ++c) {
        for (unsigned int j = 0; j < 2; ++j) {
            double code = m[c][j] * 1024 + .5;
            int integer = (int)code;
            matrix[c * 3 + j] = (int16_t)(integer - (integer > code));
        }
        matrix[c * 3 + 2] = 1024 - matrix[c * 3] - matrix[c * 3 + 1];
        unsigned int first = 6 + (model->channels == 3 ? c * FM_LUT_COLOR_POINTS : 0);
        for (unsigned int i = 0; i < FM_LUT_COLOR_POINTS; ++i)
            points[c][i] = (uint16_t)(model->x[first + i] * FM_LUT_MAX_Y + .5);
    }
}

/* Transfer functions operate on positive normal inputs when they take logs.
 * Reduce to [sqrt(.5), sqrt(2)] and sum the odd terms of 2*atanh(t); this range
 * makes the omitted term smaller than double precision. */
static double FM_log(double value)
{
    union { double x; uint64_t bits; } number = { .x = value };
    int exponent = (int)(number.bits >> 52) - 1023;
    number.bits = (number.bits & UINT64_C(0xfffffffffffff)) | UINT64_C(0x3ff0000000000000);
    if (number.x > 1.4142135623730951) {
        number.x *= .5;
        ++exponent;
    }
    double t = (number.x - 1) / (number.x + 1);
    double t2 = t * t;
    double odd = 1 + t2 * (1.0 / 3 + t2 * (1.0 / 5 + t2 * (1.0 / 7 + t2 * (1.0 / 9
        + t2 * (1.0 / 11 + t2 * (1.0 / 13 + t2 * (1.0 / 15 + t2 * (1.0 / 17))))))));
    return exponent * .69314718055994531 + 2 * t * odd;
}

double FM_LutFit_log10(double value)
{
    return FM_log(value) * .43429448190325183;
}

double FM_LutFit_pow(double base, double exponent)
{
    if (!base)
        return 0;
    double power = FM_log(base) * exponent;
    double binary = power * 1.4426950408889634;
    if (binary < -1022 || binary > 1023 || binary != binary)
        return __builtin_nan("");
    int integral = (int)(binary + (binary < 0 ? -.5 : .5));
    double r = power - integral * .69314718055994531;
    /* Remainder |r| <= log(2)/2; exp's Taylor coefficients through r^13. */
    double polynomial = 1.0 / 6227020800.0;
    polynomial = 1.0 / 479001600 + r * polynomial;
    polynomial = 1.0 / 39916800 + r * polynomial;
    polynomial = 1.0 / 3628800 + r * polynomial;
    polynomial = 1.0 / 362880 + r * polynomial;
    polynomial = 1.0 / 40320 + r * polynomial;
    polynomial = 1.0 / 5040 + r * polynomial;
    polynomial = 1.0 / 720 + r * polynomial;
    polynomial = 1.0 / 120 + r * polynomial;
    polynomial = 1.0 / 24 + r * polynomial;
    polynomial = 1.0 / 6 + r * polynomial;
    polynomial = .5 + r * polynomial;
    polynomial = 1 + r * polynomial;
    polynomial = 1 + r * polynomial;
    union { uint64_t bits; double x; } scale = { .bits = (uint64_t)(1023 + integral) << 52 };
    return polynomial * scale.x;
}
