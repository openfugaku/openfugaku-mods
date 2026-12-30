/* Film recipe arithmetic for every film editor, without UI, menu or storage. The controls
 * work over a neutral film recipe: the X-T20 PROVIA profile by default, or an
 * explicit one for a film editor on another body. */
#include <string.h>
#include "fm_film_edit.h"
#include "fm_film_math.h"

const struct film_recipe FM_FilmEdit_provia = {
    .matrix = {1033, -87, 78, -72, 1155, -59, 76, -275, 1223},
    .chroma = {1076, 1399, -42, 111},
    .gains = {256, 256, 256, 256, 256},
    .segments = {2, 2, 3, 4, 5, 5, 5, 6, 6},
    .points = {0, 197, 955, 1138, 1389, 1643, 1901, 2460, 3048, 3573,
               4753, 5527, 6239, 7618, 8648, 9535, 10409, 11109, 11695,
               12297, 12738, 13163, 13986, 14554, 15070, 15576, 16026, 16383},
};

static int clamp(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static int round_five(int value)
{
    return value < 0 ? -((-value + 2) / 5 * 5) : (value + 2) / 5 * 5;
}

static int round_two(int value)
{
    return value < 0 ? -((-value + 1) / 2 * 2) : (value + 1) / 2 * 2;
}

void FM_FilmEdit_copyGroup(struct film_recipe *to, const struct film_recipe *from, int group)
{
    switch (group) {
    case FM_FILM_GROUP_CURVE:
        memcpy(to->segments, from->segments, sizeof to->segments);
        memcpy(to->points, from->points, sizeof to->points);
        to->gain_source = from->gain_source;      /* tone: the curve and its gain table */
        break;
    case FM_FILM_GROUP_MATRIX:
        memcpy(to->matrix, from->matrix, sizeof to->matrix);
        break;
    case FM_FILM_GROUP_CHROMA:
        memcpy(to->chroma, from->chroma, sizeof to->chroma);
        break;
    case FM_FILM_GROUP_LUMA:
        memcpy(to->bounds, from->bounds, sizeof to->bounds);
        memcpy(to->corrections, from->corrections, sizeof to->corrections);
        memcpy(to->gains, from->gains, sizeof to->gains);
        break;
    }
}

int FM_FilmEdit_sameGroup(const struct film_recipe *a, const struct film_recipe *b, int group)
{
    switch (group) {
    case FM_FILM_GROUP_CURVE:
        return !memcmp(a->segments, b->segments, sizeof a->segments) &&
               !memcmp(a->points, b->points, sizeof a->points) && a->gain_source == b->gain_source;
    case FM_FILM_GROUP_MATRIX:
        return !memcmp(a->matrix, b->matrix, sizeof a->matrix);
    case FM_FILM_GROUP_CHROMA:
        return !memcmp(a->chroma, b->chroma, sizeof a->chroma);
    case FM_FILM_GROUP_LUMA:
        return !memcmp(a->bounds, b->bounds, sizeof a->bounds) &&
               !memcmp(a->corrections, b->corrections, sizeof a->corrections) &&
               !memcmp(a->gains, b->gains, sizeof a->gains);
    }
    return 0;
}

/* Bend the dark and bright parts of the curve independently. Fixed ends and
 * monotone control points keep the result in the native pipeline's domain. */
void FM_FilmEdit_tone(struct film_recipe *recipe, int shadows, int highlights)
{
    int i;
    for (i = 1; i < 27; ++i) {
        int point = recipe->points[i], t = point >> 7;
        int weight = highlights * t + shadows * (128 - t);
        int adjusted = point + (t * (128 - t) * weight) / 1024;
        recipe->points[i] = (unsigned short)clamp(adjusted, recipe->points[i - 1], recipe->points[27]);
    }
}

/* Handle k (0..9) is the segment boundary point 3k. It moves together with
 * its two neighboring control points, which keeps the joint as smooth as
 * before; the end handles move with their one neighbor. */
void FM_FilmEdit_moveHandle(struct film_recipe *r, int handle, int delta)
{
    int at = 3 * handle, i;
    if (handle < 0 || handle > 9)
        return;
    for (i = at - 1; i <= at + 1; i++)
        if (i >= 0 && i < 28)
            r->points[i] = (unsigned short)clamp(r->points[i] + delta, 0, 16383);
}

/* Cell 0..8, row-major. White lock: every row keeps its sum, so neutrals stay
 * neutral. An off-diagonal change is taken from the row's diagonal; a
 * diagonal change is split between the row's two other cells. */
void FM_FilmEdit_matrixCell(struct film_recipe *r, int cell, int delta)
{
    int row = cell / 3, column = cell % 3;
    short *m = r->matrix + 3 * row;
    if (cell < 0 || cell > 8)
        return;
    if (row != column) {
        m[column] = (short)clamp(m[column] + delta, -4096, 4095);
        m[row] = (short)clamp(m[row] - delta, -4096, 4095);
    } else {
        int a = (row + 1) % 3, b = (row + 2) % 3, half = delta / 2;
        m[row] = (short)clamp(m[row] + delta, -4096, 4095);
        m[a] = (short)clamp(m[a] - half, -4096, 4095);
        m[b] = (short)clamp(m[b] - (delta - half), -4096, 4095);
    }
}

/* Scale all four chroma coefficients by (100 + percent)%. */
void FM_FilmEdit_saturation(struct film_recipe *r, int percent)
{
    int i;
    for (i = 0; i < 4; i++)
        r->chroma[i] = (short)clamp(r->chroma[i] * (100 + percent) / 100, -4096, 4095);
}

/* Rotate the chroma transform by a small angle (degrees, |degrees| <= 5):
 * C' = R(theta) C, with sin and cos in Q14 from a short table. */
void FM_FilmEdit_rotate(struct film_recipe *r, int degrees)
{
    static const short sin_q14[] = {0, 286, 572, 857, 1143, 1428};
    static const short cos_q14[] = {16384, 16382, 16374, 16362, 16344, 16322};
    int n = degrees < 0 ? -degrees : degrees, s, c;
    int a, b, d, e;
    if (n > 5)
        n = 5;
    s = degrees < 0 ? -sin_q14[n] : sin_q14[n];
    c = cos_q14[n];
    a = r->chroma[0]; b = r->chroma[1]; d = r->chroma[2]; e = r->chroma[3];
    r->chroma[0] = (short)clamp((c * a - s * d) >> 14, -4096, 4095);
    r->chroma[1] = (short)clamp((c * b - s * e) >> 14, -4096, 4095);
    r->chroma[2] = (short)clamp((s * a + c * d) >> 14, -4096, 4095);
    r->chroma[3] = (short)clamp((s * b + c * e) >> 14, -4096, 4095);
}

void FM_FilmEdit_luma(struct film_recipe *r, int s, int step)
{
    if (s < 5) {
        int v = r->corrections[s] + 8 * step;
        r->corrections[s] = (short)(v < -1024 ? -1024 : v > 1023 ? 1023 : v);
    } else if (s < 10) {
        int v = r->gains[s - 5] + 8 * step;
        r->gains[s - 5] = (unsigned short)(v < 0 ? 0 : v > 1023 ? 1023 : v);
    } else {
        /* An edge pushes its neighbors along, so edges that start
         * together (Classic Neg's are all 0) can still be spread. */
        int k = s - 10, j, v = r->bounds[k] + 2 * step;
        v = v < 0 ? 0 : v > 255 ? 255 : v;
        r->bounds[k] = (unsigned char)v;
        for (j = k + 1; j < 4; j++) if (r->bounds[j] < v) r->bounds[j] = (unsigned char)v;
        for (j = 0; j < k; j++) if (r->bounds[j] > v) r->bounds[j] = (unsigned char)v;
    }
}

/* Integer square root, for the chroma transform's scale. */
static int isqrt(int v)
{
    int r = 0, b = 1 << 30;
    if (v <= 0) return 0;
    while (b > v) b >>= 2;
    while (b) {
        if (v >= r + b) { v -= r + b; r = (r >> 1) + b; } else r >>= 1;
        b >>= 2;
    }
    return r;
}

/* Hue rotation of the chroma transform's first column, in tenths of a
 * degree (atan approximation, good to 0.3 degrees within +-45). */
int FM_FilmEdit_hueTenths(const struct film_recipe *r)
{
    int x = r->chroma[0], y = r->chroma[2], z, neg = 0;
    if (x == 0) return y >= 0 ? 900 : -900;
    if (x < 0) { x = -x; y = -y; }
    z = y * 1024 / x;
    if (z < 0) { z = -z; neg = 1; }
    if (z > 1024) z = 1024;
    z = z * (5572 - 1100 * z / 1024 * z / 1024) / 10240;
    return neg ? -z : z;
}

int FM_FilmEdit_chromaScale(const struct film_recipe *r)
{
    return (isqrt(r->chroma[0] * r->chroma[0] + r->chroma[2] * r->chroma[2]) +
            isqrt(r->chroma[1] * r->chroma[1] + r->chroma[3] * r->chroma[3])) / 2;
}

/* The public tools are orthogonal factors of the native recipe. The matrix
 * stores white-preserving COLOR MIX rows and independent red/blue channel
 * gains in each row sum. */
static int matrix_row_sum(const struct film_recipe *r, int row)
{
    return r->matrix[row * 3] + r->matrix[row * 3 + 1] + r->matrix[row * 3 + 2];
}

static int same_matrix_factor(const struct film_recipe *a, const struct film_recipe *b,
                              enum focal_film_editor_group group)
{
    int row, col;
    for (row = 0; row < 3; ++row) {
        const int as = matrix_row_sum(a, row), bs = matrix_row_sum(b, row);
        if (group == FILM_EDITOR_GROUP_CHANNELS) {
            if (row == 1) continue;
            if (as != bs) return 0;
            continue;
        }
        if (!as || !bs) {
            for (col = 0; col < 3; ++col)
                if (a->matrix[row * 3 + col] != b->matrix[row * 3 + col]) return 0;
        } else for (col = 0; col < 3; ++col) {
            long difference = (long)a->matrix[row * 3 + col] * bs -
                              (long)b->matrix[row * 3 + col] * as;
            if (difference < 0) difference = -difference;
            if (difference > (as > bs ? as : bs)) return 0;
        }
    }
    return 1;
}

int focal_film_edit_tool_equal(const struct film_recipe *a, const struct film_recipe *b,
                               enum focal_film_editor_group group)
{
    switch (group) {
    case FILM_EDITOR_GROUP_CURVE: return FM_FilmEdit_sameGroup(a, b, FM_FILM_GROUP_CURVE);
    case FILM_EDITOR_GROUP_COLOR: return FM_FilmEdit_sameGroup(a, b, FM_FILM_GROUP_CHROMA);
    case FILM_EDITOR_GROUP_MIX: return same_matrix_factor(a, b, group);
    case FILM_EDITOR_GROUP_TONE: return FM_FilmEdit_sameGroup(a, b, FM_FILM_GROUP_LUMA);
    case FILM_EDITOR_GROUP_CHANNELS: return same_matrix_factor(a, b, group);
    default: return 0;
    }
}

void focal_film_edit_copy_tool(struct film_recipe *to, const struct film_recipe *from,
                               enum focal_film_editor_group group)
{
    int row, col;
    if (group == FILM_EDITOR_GROUP_CURVE) {
        FM_FilmEdit_copyGroup(to, from, FM_FILM_GROUP_CURVE);
    } else if (group == FILM_EDITOR_GROUP_COLOR) {
        FM_FilmEdit_copyGroup(to, from, FM_FILM_GROUP_CHROMA);
    } else if (group == FILM_EDITOR_GROUP_TONE) {
        FM_FilmEdit_copyGroup(to, from, FM_FILM_GROUP_LUMA);
    } else if (group == FILM_EDITOR_GROUP_MIX) {
        for (row = 0; row < 3; ++row) {
            const int source_sum = matrix_row_sum(from, row);
            const int target_sum = matrix_row_sum(to, row);
            int copied_sum = 0;
            for (col = 0; col < 3; ++col) {
                const int value = from->matrix[row * 3 + col];
                to->matrix[row * 3 + col] = (short)(source_sum ?
                    clamp((value * target_sum + (value >= 0 ? source_sum / 2 : -source_sum / 2)) /
                          source_sum, -4096, 4095) : value);
                copied_sum += to->matrix[row * 3 + col];
            }
            to->matrix[row * 3 + row] = (short)clamp(
                to->matrix[row * 3 + row] + target_sum - copied_sum, -4096, 4095);
        }
    } else if (group == FILM_EDITOR_GROUP_CHANNELS) {
        for (row = 0; row < 3; ++row) {
            if (row == 1) continue;
            const int source_sum = matrix_row_sum(from, row);
            const int target_sum = matrix_row_sum(to, row);
            if (!target_sum) continue;
            for (col = 0; col < 3; ++col) {
                const int value = to->matrix[row * 3 + col];
                to->matrix[row * 3 + col] = (short)clamp(
                    (value * source_sum + (value >= 0 ? target_sum / 2 : -target_sum / 2)) /
                    target_sum, -4096, 4095);
            }
            to->matrix[row * 3 + row] = (short)clamp(
                to->matrix[row * 3 + row] + source_sum - matrix_row_sum(to, row), -4096, 4095);
        }
    }
}

/* COLOR's controls over the chroma matrix, as the prototype models them.
 * The matrix is C·N, N the neutral film's, and C = R(hue)·P with
 * P = s·(I + w·d·dᵀ) + r·(d·eᵀ + e·dᵀ): s the saturation, w the warm/cool
 * stretch along the orange-blue axis d = (-0.6, 0.8), e = (0.8, 0.6) across
 * it, and r what neither explains, kept as it is. */
struct chroma_controls { float saturation, hue, warmth, residual; };

static int rounded_div(int numerator, int denominator)
{
    if (denominator <= 0) return 0;
    return numerator < 0 ? (numerator - denominator / 2) / denominator :
        (numerator + denominator / 2) / denominator;
}

static int rounded(float value)
{
    return (int)(value + (value < 0 ? -0.5f : 0.5f));
}

/* COLOR's C = M·N⁻¹, row by row. */
static int chroma_relative(const short *m, const struct film_recipe *neutral, float c[4])
{
    const short *n = neutral->chroma;
    const float det = (float)n[0] * n[3] - (float)n[1] * n[2];
    if (det == 0.0f) return 0;
    c[0] = ((float)m[0] * n[3] - (float)m[1] * n[2]) / det;
    c[1] = ((float)m[1] * n[0] - (float)m[0] * n[1]) / det;
    c[2] = ((float)m[2] * n[3] - (float)m[3] * n[2]) / det;
    c[3] = ((float)m[3] * n[0] - (float)m[2] * n[1]) / det;
    return 1;
}

static void chroma_store(short *m, const struct film_recipe *neutral, const float c[4])
{
    const short *n = neutral->chroma;
    const float out[4] = {
        c[0] * n[0] + c[1] * n[2], c[0] * n[1] + c[1] * n[3],
        c[2] * n[0] + c[3] * n[2], c[2] * n[1] + c[3] * n[3],
    };
    for (int i = 0; i < 4; ++i)
        m[i] = (short)clamp(rounded(out[i]), -4096, 4095);
}

static void chroma_read(const short *m, const struct film_recipe *neutral,
                        struct chroma_controls *controls)
{
    float c[4];
    controls->saturation = 1.0f;
    controls->hue = controls->warmth = controls->residual = 0.0f;
    if (!chroma_relative(m, neutral, c)) return;
    /* C = M·N⁻¹ */
    const float c00 = c[0], c01 = c[1], c10 = c[2], c11 = c[3];
    const float hue = film_atan2(c10 - c01, c00 + c11);
    const float cs = film_cos(hue), sn = film_sin(hue);
    /* P = R(hue)ᵀ·C, symmetric up to rounding. */
    const float p00 = cs * c00 + sn * c10, p11 = -sn * c01 + cs * c11;
    const float p01 = (cs * c01 + sn * c11 + -sn * c00 + cs * c10) * 0.5f;
    const float dd = 0.36f * p00 - 0.96f * p01 + 0.64f * p11;
    const float ee = 0.64f * p00 + 0.96f * p01 + 0.36f * p11;
    const float de = -0.48f * p00 + 0.28f * p01 + 0.48f * p11;
    controls->hue = hue;
    controls->saturation = ee;
    controls->warmth = ee > 0.001f ? dd / ee - 1.0f : 0.0f;
    controls->residual = de;
}

static void chroma_write(short *m, const struct film_recipe *neutral,
                         const struct chroma_controls *controls)
{
    const float s = controls->saturation, sw = s * controls->warmth, r = controls->residual;
    /* P = s·I + s·w·d·dᵀ + r·(d·eᵀ + e·dᵀ) */
    const float p00 = s + 0.36f * sw - 0.96f * r;
    const float p01 = -0.48f * sw + 0.28f * r;
    const float p11 = s + 0.64f * sw + 0.96f * r;
    const float cs = film_cos(controls->hue), sn = film_sin(controls->hue);
    const float c00 = cs * p00 - sn * p01, c01 = cs * p01 - sn * p11;
    const float c10 = sn * p00 + cs * p01, c11 = sn * p01 + cs * p11;
    const float c[4] = {c00, c01, c10, c11};
    chroma_store(m, neutral, c);
}

/* COLOR MIX as the prototype models it: each primary's hue turn and
 * saturation, solved into a matrix X that keeps white, relative to the
 * neutral film's mix N. The film stores A = X·N with each row scaled by its
 * channel gain (CHANNELS). */
struct mix_primaries { float hue[3], saturation[3]; };

static void row_normalized(const struct film_recipe *r, float out[9])
{
    for (int row = 0; row < 3; ++row) {
        const int sum = matrix_row_sum(r, row);
        for (int col = 0; col < 3; ++col)
            out[row * 3 + col] = sum ? (float)r->matrix[row * 3 + col] / sum : row == col;
    }
}

static int invert3(const float m[9], float out[9])
{
    const float c00 = m[4] * m[8] - m[5] * m[7], c01 = m[5] * m[6] - m[3] * m[8],
        c02 = m[3] * m[7] - m[4] * m[6];
    const float det = m[0] * c00 + m[1] * c01 + m[2] * c02;
    if (det > -1e-6f && det < 1e-6f) return 0;
    out[0] = c00 / det; out[3] = c01 / det; out[6] = c02 / det;
    out[1] = (m[2] * m[7] - m[1] * m[8]) / det;
    out[4] = (m[0] * m[8] - m[2] * m[6]) / det;
    out[7] = (m[1] * m[6] - m[0] * m[7]) / det;
    out[2] = (m[1] * m[5] - m[2] * m[4]) / det;
    out[5] = (m[2] * m[3] - m[0] * m[5]) / det;
    out[8] = (m[0] * m[4] - m[1] * m[3]) / det;
    return 1;
}

static void multiply3(const float a[9], const float b[9], float out[9])
{
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 3; ++col)
            out[row * 3 + col] = a[row * 3] * b[col] + a[row * 3 + 1] * b[3 + col] +
                a[row * 3 + 2] * b[6 + col];
}

/* X = A·N⁻¹ with A and N's rows normalized to keep white. */
static void mix_relative(const struct film_recipe *r, const struct film_recipe *neutral, float x[9])
{
    float a[9], n[9], inverse[9];
    row_normalized(r, a);
    row_normalized(neutral, n);
    if (invert3(n, inverse)) multiply3(a, inverse, x);
    else memcpy(x, a, 9 * sizeof *x);
}

/* The film's matrix from X, each row keeping its channel gain. */
static void mix_store(struct film_recipe *r, const struct film_recipe *neutral, const float x[9])
{
    float n[9], a[9];
    row_normalized(neutral, n);
    multiply3(x, n, a);
    for (int row = 0; row < 3; ++row) {
        const int sum = matrix_row_sum(r, row);
        if (!sum) continue;
        int written = 0;
        for (int col = 0; col < 3; ++col) {
            r->matrix[row * 3 + col] = (short)clamp(rounded(a[row * 3 + col] * sum), -4096, 4095);
            written += r->matrix[row * 3 + col];
        }
        r->matrix[row * 3 + row] = (short)clamp(r->matrix[row * 3 + row] + sum - written, -4096, 4095);
    }
}

static void mix_fit(const struct film_recipe *r, const struct film_recipe *neutral,
                    struct mix_primaries *p)
{
    float x[9];
    const float third = 1.0f / 3.0f, axis = 0.57735027f;
    mix_relative(r, neutral, x);
    for (int c = 0; c < 3; ++c) {
        const float mean = (x[c] + x[3 + c] + x[6 + c]) * third;
        float v[3], h[3];
        for (int k = 0; k < 3; ++k) {
            v[k] = x[k * 3 + c] - mean;
            h[k] = (k == c) - third;
        }
        const float cross = h[1] * v[2] - h[2] * v[1] + h[2] * v[0] - h[0] * v[2] +
            h[0] * v[1] - h[1] * v[0];
        p->hue[c] = film_atan2(axis * cross, h[0] * v[0] + h[1] * v[1] + h[2] * v[2]);
        p->saturation[c] = (film_sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) /
            film_sqrt(h[0] * h[0] + h[1] * h[1] + h[2] * h[2]) - 1.0f) * 100.0f;
    }
}

static void mix_read(const struct film_recipe *r, const struct film_recipe *neutral,
                     struct mix_primaries *p)
{
    mix_fit(r, neutral, p);
}

static void mix_write(struct film_recipe *r, const struct film_recipe *neutral,
                      const struct mix_primaries *p)
{
    const float third = 1.0f / 3.0f, axis = 0.57735027f;
    float columns[3][3], drift[3] = {0}, x[9];
    for (int c = 0; c < 3; ++c) {
        float h[3];
        for (int k = 0; k < 3; ++k) h[k] = (k == c) - third;
        const float cross[3] = {axis * (h[2] - h[1]), axis * (h[0] - h[2]), axis * (h[1] - h[0])};
        const float cs = film_cos(p->hue[c]), sn = film_sin(p->hue[c]);
        const float scale = 1.0f + p->saturation[c] / 100.0f;
        for (int k = 0; k < 3; ++k) {
            columns[c][k] = (h[k] * cs + cross[k] * sn) * scale;
            drift[k] += columns[c][k] * third;
        }
    }
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 3; ++col)
            x[row * 3 + col] = third + columns[col][row] - drift[row];
    mix_store(r, neutral, x);
}

/* CHANNELS' red and blue gains, -5..5 around the neutral 1.00. */
static const short channel_gain[11] = {724, 776, 832, 891, 956, 1024, 1097, 1176, 1261, 1352, 1450};

static int channel_value(const struct film_recipe *r, const struct film_recipe *neutral, int row)
{
    const int baseline = matrix_row_sum(neutral, row);
    const int native_sum = matrix_row_sum(r, row);
    const int sum = baseline ? native_sum * 1024 / baseline : native_sum;
    int best = 0, i, error = 0x7fffffffu;
    for (i = -5; i <= 5; ++i) {
        const int distance = sum > channel_gain[i + 5] ? sum - channel_gain[i + 5] :
            channel_gain[i + 5] - sum;
        if (distance < error) { error = distance; best = i; }
    }
    return best;
}

enum focal_film_editor_group focal_film_edit_control_group(enum focal_film_editor_control control)
{
    switch (control) {
    case FILM_CONTROL_CURVE_LINKED_POINT:
    case FILM_CONTROL_CURVE_FREE_POINT: return FILM_EDITOR_GROUP_CURVE;
    case FILM_CONTROL_COLOR_SATURATION:
    case FILM_CONTROL_COLOR_HUE:
    case FILM_CONTROL_COLOR_WARMTH: return FILM_EDITOR_GROUP_COLOR;
    case FILM_CONTROL_MIX_HUE:
    case FILM_CONTROL_MIX_SATURATION:
    case FILM_CONTROL_MIX_CELL: return FILM_EDITOR_GROUP_MIX;
    case FILM_CONTROL_COLOR_CELL: return FILM_EDITOR_GROUP_COLOR;
    case FILM_CONTROL_TONE_BAND_SATURATION:
    case FILM_CONTROL_TONE_BAND_SHIFT:
    case FILM_CONTROL_TONE_EDGE: return FILM_EDITOR_GROUP_TONE;
    case FILM_CONTROL_CHANNEL_RED:
    case FILM_CONTROL_CHANNEL_BLUE: return FILM_EDITOR_GROUP_CHANNELS;
    default: return FILM_EDITOR_GROUP_COUNT;
    }
}

int focal_film_edit_value_with(const struct film_recipe *r, const struct film_recipe *neutral,
                               enum focal_film_editor_control control, unsigned int index)
{
    switch (control) {
    case FILM_CONTROL_CURVE_LINKED_POINT:
    case FILM_CONTROL_CURVE_FREE_POINT: return index < FILM_CURVE_POINT_COUNT ? r->points[index] : 0;
    case FILM_CONTROL_COLOR_SATURATION: {
        struct chroma_controls controls;
        chroma_read(r->chroma, neutral, &controls);
        return clamp(round_five(rounded((controls.saturation - 1.0f) * 100.0f)), -100, 100);
    }
    case FILM_CONTROL_COLOR_HUE: {
        struct chroma_controls controls;
        chroma_read(r->chroma, neutral, &controls);
        return clamp(rounded(controls.hue), -180, 180);
    }
    case FILM_CONTROL_COLOR_WARMTH: {
        struct chroma_controls controls;
        chroma_read(r->chroma, neutral, &controls);
        return clamp(round_five(rounded(controls.warmth * 100.0f)), -100, 100);
    }
    case FILM_CONTROL_MIX_HUE:
    case FILM_CONTROL_MIX_SATURATION:
        if (index >= 3) return 0;
        {
            struct mix_primaries p;
            mix_read(r, neutral, &p);
            return control == FILM_CONTROL_MIX_HUE ?
                clamp(round_two(rounded(p.hue[index])), -180, 180) :
                clamp(round_five(rounded(p.saturation[index])), -100, 100);
        }
    case FILM_CONTROL_TONE_BAND_SATURATION:
        if (index < 5) {
            const int numerator = ((int)r->gains[index] - 256) * 100;
            const int percent = numerator < 0 ? (numerator - 128) / 256 : (numerator + 128) / 256;
            return round_five(percent);
        }
        return 0;
    case FILM_CONTROL_TONE_BAND_SHIFT:
        return index < 5 ? r->corrections[index] : 0;
    case FILM_CONTROL_TONE_EDGE:
        return index < 4 ? r->bounds[index] : 0;
    case FILM_CONTROL_CHANNEL_RED: return channel_value(r, neutral, 0);
    case FILM_CONTROL_CHANNEL_BLUE: return channel_value(r, neutral, 2);
    case FILM_CONTROL_COLOR_CELL: {
        float c[4];
        return index < 4 && chroma_relative(r->chroma, neutral, c) ? rounded(c[index] * 100.0f) : 0;
    }
    case FILM_CONTROL_MIX_CELL: {
        float x[9];
        if (index >= 9) return 0;
        mix_relative(r, neutral, x);
        return rounded(x[index] * 100.0f);
    }
    default: return 0;
    }
}

int focal_film_edit_value(const struct film_recipe *r, enum focal_film_editor_control control,
                          unsigned int index)
{
    return focal_film_edit_value_with(r, &FM_FilmEdit_provia, control, index);
}

static void set_mix_value(struct film_recipe *r, const struct film_recipe *neutral,
                          int index, int hue, int value)
{
    struct mix_primaries p;
    mix_read(r, neutral, &p);
    if (hue) p.hue[index] = (float)round_two(clamp(value, -180, 180));
    else p.saturation[index] = (float)round_five(clamp(value, -100, 100));
    mix_write(r, neutral, &p);
}

static void set_channel(struct film_recipe *r, const struct film_recipe *neutral, int row, int value)
{
    const int current = matrix_row_sum(r, row);
    const int source_sum = matrix_row_sum(neutral, row);
    const int target = (source_sum * channel_gain[clamp(value, -5, 5) + 5] + 512) / 1024;
    int col, result_sum = 0;
    if (!current) return;
    for (col = 0; col < 3; ++col) {
        const int cell = r->matrix[row * 3 + col];
        r->matrix[row * 3 + col] = (short)clamp(
            (cell * target + (cell >= 0 ? current / 2 : -current / 2)) / current,
            -4096, 4095);
        result_sum += r->matrix[row * 3 + col];
    }
    r->matrix[row * 3 + row] = (short)clamp(
        r->matrix[row * 3 + row] + target - result_sum, -4096, 4095);
}

static void link_curve_handles(struct film_recipe *r, unsigned int point, int value)
{
    const unsigned int knot = film_curve_knot(point), center = knot * 3u;
    if (!knot || knot == 9) { r->points[point] = (unsigned short)clamp(value, 0, 16383); return; }
    const unsigned int other = 2u * center - point;
    int selected_span = film_curve_span(r->segments[point < center ? knot - 1 : knot]);
    int other_span = film_curve_span(r->segments[point < center ? knot : knot - 1]);
    int divisor = selected_span, remainder = other_span;
    while (remainder) {
        const int next = divisor % remainder;
        divisor = remainder;
        remainder = next;
    }
    selected_span /= divisor;
    other_span /= divisor;
    const int center_y = r->points[center];
    int low = -center_y / selected_span, high = (16383 - center_y) / selected_span;
    const int other_low = (center_y - 16383) / other_span, other_high = center_y / other_span;
    if (other_low > low) low = other_low;
    if (other_high < high) high = other_high;
    const int slope = clamp(rounded_div(value - center_y, selected_span), low, high);
    r->points[point] = (unsigned short)(center_y + slope * selected_span);
    r->points[other] = (unsigned short)(center_y - slope * other_span);
}

static int set_curve_point(struct film_recipe *r, unsigned int point, int value, int linked)
{
    if (point >= FILM_CURVE_POINT_COUNT) return 0;
    const unsigned int center = film_curve_knot(point) * 3u;
    const unsigned int first = center ? center - 1 : center;
    const unsigned int last = center < FILM_CURVE_POINT_COUNT - 1 ? center + 1 : center;
    unsigned short before[3];
    const unsigned int count = last - first + 1;
    memcpy(before, &r->points[first], count * sizeof *before);
    if (point == center) {
        int low = -r->points[point], high = 16383 - r->points[point];
        for (unsigned int i = first; linked && i <= last; ++i) {
            if (-(int)r->points[i] > low) low = -(int)r->points[i];
            if (16383 - r->points[i] < high) high = 16383 - r->points[i];
        }
        FM_FilmEdit_moveHandle(r, (int)(center / 3u), clamp(value - r->points[point], low, high));
    } else if (linked) {
        link_curve_handles(r, point, value);
    } else {
        r->points[point] = (unsigned short)clamp(value, 0, 16383);
    }
    return memcmp(before, &r->points[first], count * sizeof *before) != 0;
}

int focal_film_edit_set_value_with(struct film_recipe *r, const struct film_recipe *neutral,
                                   enum focal_film_editor_control control,
                                   unsigned int index, int value)
{
    int current = focal_film_edit_value_with(r, neutral, control, index), delta = value - current;
    switch (control) {
    case FILM_CONTROL_COLOR_CELL: {
        float c[4];
        if (index >= 4 || !delta || !chroma_relative(r->chroma, neutral, c)) return 0;
        c[index] = clamp(value, -400, 400) / 100.0f;
        chroma_store(r->chroma, neutral, c);
        return 1;
    }
    case FILM_CONTROL_MIX_CELL: {
        float x[9];
        const unsigned int row = index / 3;
        if (index >= 9 || index == row * 4 || !delta) return 0;
        mix_relative(r, neutral, x);
        x[index] = clamp(value, -400, 400) / 100.0f;
        x[row * 4] = 1.0f;
        for (unsigned int col = 0; col < 3; ++col)
            if (row * 3 + col != row * 4) x[row * 4] -= x[row * 3 + col];
        mix_store(r, neutral, x);
        return 1;
    }
    case FILM_CONTROL_CURVE_LINKED_POINT:
    case FILM_CONTROL_CURVE_FREE_POINT:
        return set_curve_point(r, index, value, control == FILM_CONTROL_CURVE_LINKED_POINT);
    case FILM_CONTROL_COLOR_SATURATION:
    case FILM_CONTROL_COLOR_HUE:
    case FILM_CONTROL_COLOR_WARMTH: {
        struct chroma_controls controls;
        short before[4];
        memcpy(before, r->chroma, sizeof before);
        chroma_read(r->chroma, neutral, &controls);
        if (control == FILM_CONTROL_COLOR_SATURATION)
            controls.saturation = 1.0f + clamp(value, -100, 100) / 100.0f;
        else if (control == FILM_CONTROL_COLOR_HUE)
            controls.hue = (float)clamp(value, -180, 180);
        else controls.warmth = clamp(value, -100, 100) / 100.0f;
        chroma_write(r->chroma, neutral, &controls);
        return memcmp(before, r->chroma, sizeof before) != 0;
    }
    case FILM_CONTROL_MIX_HUE:
    case FILM_CONTROL_MIX_SATURATION:
        if (index >= 3 || !delta) return 0;
        set_mix_value(r, neutral, (int)index, control == FILM_CONTROL_MIX_HUE, value);
        return 1;
    case FILM_CONTROL_TONE_BAND_SATURATION:
        if (index >= 5) return 0;
        {
        const unsigned short old_gain = r->gains[index];
        value = clamp(value, -100, 100);
        value = round_five(value);
        r->gains[index] = (unsigned short)clamp((256 * (100 + value) + 50) / 100, 0, 512);
        return r->gains[index] != old_gain;
        }
    case FILM_CONTROL_TONE_BAND_SHIFT:
        if (index >= 5) return 0;
        value = clamp(value, -1024, 1023);
        r->corrections[index] = (short)value;
        return value != current;
    case FILM_CONTROL_TONE_EDGE:
        if (index >= 4) return 0;
        value = clamp(value, index ? r->bounds[index - 1] : 0,
                      index < 3 ? r->bounds[index + 1] : 255);
        r->bounds[index] = (unsigned char)value;
        return value != current;
    case FILM_CONTROL_CHANNEL_RED:
        set_channel(r, neutral, 0, value);
        return value != current;
    case FILM_CONTROL_CHANNEL_BLUE:
        set_channel(r, neutral, 2, value);
        return value != current;
    default: return 0;
    }
}

int focal_film_edit_set_value(struct film_recipe *r, enum focal_film_editor_control control,
                              unsigned int index, int value)
{
    return focal_film_edit_set_value_with(r, &FM_FilmEdit_provia, control, index, value);
}

int focal_film_edit_values_equal_with(const struct film_recipe *a, const struct film_recipe *b,
                                      const struct film_recipe *neutral,
                                      enum focal_film_editor_group group)
{
    static const struct { unsigned char control, count; } shown[FILM_EDITOR_GROUP_COUNT][3] = {
        [FILM_EDITOR_GROUP_CURVE] = {{FILM_CONTROL_CURVE_FREE_POINT, FILM_CURVE_POINT_COUNT}},
        [FILM_EDITOR_GROUP_COLOR] = {{FILM_CONTROL_COLOR_CELL, 4}},
        [FILM_EDITOR_GROUP_MIX] = {{FILM_CONTROL_MIX_CELL, 9}},
        [FILM_EDITOR_GROUP_TONE] = {{FILM_CONTROL_TONE_BAND_SATURATION, 5},
                                    {FILM_CONTROL_TONE_BAND_SHIFT, 5}, {FILM_CONTROL_TONE_EDGE, 4}},
        [FILM_EDITOR_GROUP_CHANNELS] = {{FILM_CONTROL_CHANNEL_RED, 1}, {FILM_CONTROL_CHANNEL_BLUE, 1}},
    };
    if (group < 0 || group >= FILM_EDITOR_GROUP_COUNT) return 0;
    for (unsigned int i = 0; i < 3; ++i)
        for (unsigned int index = 0; index < shown[group][i].count; ++index)
            if (focal_film_edit_value_with(a, neutral, shown[group][i].control, index) !=
                focal_film_edit_value_with(b, neutral, shown[group][i].control, index)) return 0;
    return 1;
}

int focal_film_edit_values_equal(const struct film_recipe *a, const struct film_recipe *b,
                                 enum focal_film_editor_group group)
{
    return focal_film_edit_values_equal_with(a, b, &FM_FilmEdit_provia, group);
}

int focal_film_edit_adjust_value_with(struct film_recipe *r, const struct film_recipe *neutral,
                                      enum focal_film_editor_control control,
                                      unsigned int index, int steps)
{
    int delta;
    switch (control) {
    case FILM_CONTROL_CURVE_LINKED_POINT:
    case FILM_CONTROL_CURVE_FREE_POINT: delta = (film_curve_is_handle(index) ? 32 : 96) * steps; break;
    case FILM_CONTROL_COLOR_SATURATION:
    case FILM_CONTROL_COLOR_WARMTH:
    case FILM_CONTROL_TONE_BAND_SATURATION: delta = 5 * steps; break;
    case FILM_CONTROL_COLOR_HUE: delta = steps; break;
    case FILM_CONTROL_MIX_HUE:
        delta = 2 * steps; break;
    case FILM_CONTROL_MIX_SATURATION: delta = 5 * steps; break;
    case FILM_CONTROL_TONE_BAND_SHIFT: delta = 8 * steps; break;
    case FILM_CONTROL_TONE_EDGE: delta = 2 * steps; break;
    case FILM_CONTROL_CHANNEL_RED:
    case FILM_CONTROL_CHANNEL_BLUE:
    case FILM_CONTROL_COLOR_CELL:
    case FILM_CONTROL_MIX_CELL: delta = steps; break;
    default: return 0;
    }
    return focal_film_edit_set_value_with(r, neutral, control, index,
                                          focal_film_edit_value_with(r, neutral, control, index) + delta);
}

int focal_film_edit_adjust_value(struct film_recipe *r, enum focal_film_editor_control control,
                                 unsigned int index, int steps)
{
    return focal_film_edit_adjust_value_with(r, &FM_FilmEdit_provia, control, index, steps);
}
