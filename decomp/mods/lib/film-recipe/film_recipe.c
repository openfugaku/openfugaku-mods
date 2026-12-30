#include "fm_film_recipe.h"

static const unsigned short matrix_scale[10] = { 800, 632, 503, 400, 316, 251, 200, 158, 126, 100 };

unsigned int FM_film_matrix_scale_percent(unsigned int mode, unsigned int on, unsigned int step,
                                          unsigned int own)
{
    if (mode != 7 || !on)
        return 0;
    if (step < 10)
        return matrix_scale[step];
    return step <= 12 ? own : 100;
}

void FM_film_matrix_substitute(short *values, const short *recipe, int identity_row,
                               unsigned int percent)
{
    unsigned int i;
    for (i = 0; i < FM_FILM_MATRIX_VALUES; ++i) values[i] = recipe[i];
    if (identity_row) {
        values[0] = 0x400;
        values[1] = values[2] = 0;
    }
    if (percent)
        for (i = 0; i < FM_FILM_MATRIX_VALUES; ++i)
            values[i] = (short)(values[i] * (int)percent / 100);
}

void FM_film_chroma_base(long long *out, const short *chroma)
{
    out[0] = chroma[0];
    out[1] = chroma[2];
    out[2] = chroma[3];
    out[3] = chroma[1];
}

void FM_film_luma_bands(unsigned char *enable, unsigned char *edges, unsigned short *pairs,
                        unsigned int luma, const unsigned char *bounds, const short *corrections,
                        const unsigned short *gains)
{
    unsigned int i;

    *enable = (unsigned char)luma;
    for (i = 0; i < FM_FILM_LUMA_EDGES; i++)
        edges[i] = bounds[i];
    for (i = 0; i < FM_FILM_LUMA_BANDS; i++) {
        pairs[2 * i] = (unsigned short)corrections[i];
        pairs[2 * i + 1] = gains[i];
    }
}

void FM_film_tone_knots(unsigned short *out, const unsigned short *knots, unsigned int count)
{
    unsigned int i;

    for (i = 0; i < count; i++)
        out[i] = knots[i];
}

void FM_film_tone_rescale(unsigned short *out, const unsigned short *at, const unsigned short *moved,
                          unsigned int count)
{
    unsigned int i;

    for (i = 0; i < count; i++)
        if (at[i])
            out[i] = (unsigned short)(((unsigned int)out[i] * moved[i] + at[i] / 2u) / at[i]);
}

void FM_film_tone_transfer(unsigned short *knots, unsigned int count, const unsigned short table[FM_FILM_GRADE_STEPS])
{
    for (unsigned int i = 0; i < count; i++) {
        unsigned int v = knots[i] > 16383u ? 16383u : knots[i], step = v >> 10, part = v & 1023u;
        int low = table[step], high = table[step + 1u];
        /* The last step ends at 16383, not 16384. */
        knots[i] = (unsigned short)(low + (high - low) * (int)part / (step == 15u ? 1023 : 1024));
    }
}

/* matrix = mix x matrix: the mix acts on the film's output colors. */
void FM_film_matrix_mix(short matrix[9], const short mix[9])
{
    short out[9];
    for (unsigned int row = 0; row < 3; row++)
        for (unsigned int col = 0; col < 3; col++) {
            int sum = 2048;
            for (unsigned int k = 0; k < 3; k++)
                sum += mix[row * 3 + k] * matrix[k * 3 + col];
            sum >>= 12;
            out[row * 3 + col] = (short)(sum < -4096 ? -4096 : sum > 4095 ? 4095 : sum);
        }
    for (unsigned int i = 0; i < 9; i++)
        matrix[i] = out[i];
}

enum { FULL = 16383, CODES = 65280 };   /* u14, and 255 codes in 1/256 */

static int limit(int v) { return v < 0 ? 0 : v > FULL ? FULL : v; }

static unsigned int root(unsigned int v)
{
    unsigned int out = 0;
    for (unsigned int bit = 1u << 14; bit; bit >>= 1)
        if ((out + bit) * (out + bit) <= v) out += bit;
    return out;
}

static void to_rgb(const int ycc[3], int rgb[3])
{
    const int cb = ycc[1], cr = ycc[2];
    const int code[3] = {ycc[0] + (int)((22970LL * cr) >> 14), ycc[0] - (int)((5638LL * cb + 11700LL * cr) >> 14),
                         ycc[0] + (int)((29032LL * cb) >> 14)};
    for (unsigned int i = 0; i < 3; ++i) {
        const int v = code[i] < 0 ? 0 : code[i] > CODES ? CODES : code[i];
        rgb[i] = (v * 257 + 512) >> 10;
        if (rgb[i] > FULL) rgb[i] = FULL;
    }
}

static int luma(const int rgb[3]) { return (4899 * rgb[0] + 9617 * rgb[1] + 1868 * rgb[2] + 8192) >> 14; }

static int to_code(int u14) { return (int)(((long long)u14 * CODES * 2 + (u14 < 0 ? -FULL : FULL)) / (2 * FULL)); }

static void to_ycc(const int rgb[3], int ycc[3])
{
    const int y = luma(rgb);
    ycc[0] = to_code(y);
    ycc[1] = to_code((int)((9246LL * (rgb[2] - y)) >> 14));
    ycc[2] = to_code((int)((11686LL * (rgb[0] - y)) >> 14));
}

static void grade(const struct FM_FilmGrade *look, int rgb[3])
{
    const int y = luma(rgb), step = y >> 8, part = y & 255;
    for (unsigned int i = 0; i < 3; ++i) {
        const short *gain = look->grade[i];
        rgb[i] = limit(rgb[i] + gain[step] + (gain[step + 1] - gain[step]) * part / 256);
    }
}

void FM_film_mix_bands(const struct FM_FilmGrade *look, const long long in[3], long long out[3])
{
    static const short hues[FM_FILM_GRADE_BANDS + 1] = {0, 128, 256, 512, 960, 1280, 1536};    /* 256 per 60 degrees */
    const unsigned int top = in[0] >= in[1] ? (in[0] >= in[2] ? 0 : 2) : in[1] >= in[2] ? 1 : 2;
    const long long low = in[0] < in[1] ? (in[0] < in[2] ? in[0] : in[2]) : in[1] < in[2] ? in[1] : in[2];
    const long long chroma = in[top] - low;
    if (chroma <= 0) {
        for (unsigned int i = 0; i < 3; ++i) out[i] = in[i];
        return;
    }
    int hue = (int)top * 512 + (int)((in[(top + 1) % 3] - in[(top + 2) % 3]) * 256 / chroma);
    if (hue < 0) hue += 1536;
    unsigned int k = 0;
    while (k + 1 < FM_FILM_GRADE_BANDS && hue >= hues[k + 1]) ++k;
    const short *const from = look->band[k], *const to = look->band[(k + 1) % FM_FILM_GRADE_BANDS];
    const int part = hue - hues[k], whole = hues[k + 1] - hues[k];
    int at[3];
    for (unsigned int i = 0; i < 3; ++i) at[i] = from[i] + (to[i] - from[i]) * part / whole;
    const long long gray = (in[0] + in[1] + in[2]) / 3;
    for (unsigned int i = 0; i < 3; ++i) {
        /* A quarter turn about the gray axis: the difference of the other two channels over the root of 3. */
        const long long turned = (in[(i + 2) % 3] - in[(i + 1) % 3]) * 2365 / 4096;
        out[i] = gray + (((in[i] - gray) * at[0] + turned * at[1] + chroma * at[2]) >> 12);
    }
}

static void matrix(const short m[9], const long long in[3], long long out[3])
{
    for (unsigned int i = 0; i < 3; ++i)
        out[i] = (m[3 * i] * in[0] + m[3 * i + 1] * in[1] + m[3 * i + 2] * in[2] + 2048) >> 12;
}

/* unmix 1: the colors have had the matrix, which gives way to the bands. */
static void mix_bands(const struct FM_FilmGrade *look, int rgb[3], int unmix)
{
    long long linear[3], out[3];            /* gamma 2 stands for the film's curve */
    for (unsigned int i = 0; i < 3; ++i) linear[i] = (long long)rgb[i] * rgb[i];
    if (unmix) {
        matrix(look->unmix, linear, out);
        for (unsigned int i = 0; i < 3; ++i) linear[i] = out[i];
    }
    FM_film_mix_bands(look, linear, out);
    for (unsigned int i = 0; i < 3; ++i)
        rgb[i] = out[i] <= 0 ? 0 : out[i] >= (long long)FULL * FULL ? FULL : (int)root((unsigned int)out[i]);
}

void FM_film_grade_ycc(void *context, int ycc[3])
{
    const struct FM_FilmGrade *look = context;
    int rgb[3];
    if (!look->graded && !look->banded) return;
    to_rgb(ycc, rgb);
    if (look->banded) mix_bands(look, rgb, 1);
    if (look->graded) grade(look, rgb);
    to_ycc(rgb, ycc);
}

void FM_film_look_ycc(void *context, int ycc[3])
{
    const struct FM_FilmGrade *look = context;
    int rgb[3];
    if (look->developed) { FM_film_grade_ycc(context, ycc); return; }
    if (!look->graded && !look->mixed && !look->curves) return;
    to_rgb(ycc, rgb);
    if (look->mixed) mix_bands(look, rgb, 0);
    for (unsigned int i = 0; i < 3; ++i) {
        unsigned short v = (unsigned short)rgb[i];
        if (look->curves & 1u) FM_film_tone_transfer(&v, 1, look->tone[0]);
        if (look->curves & (2u << i)) FM_film_tone_transfer(&v, 1, look->tone[1 + i]);
        rgb[i] = v;
    }
    if (look->graded) grade(look, rgb);
    to_ycc(rgb, ycc);
}

struct FM_LookPlan FM_LookPipeline_plan(int base_film_has_lut, int user_lut_active,
                                        int body_has_rgb_curves, const struct FM_FilmGrade *look)
{
    struct FM_LookPlan plan = {0, 0, 0};
    int curves_fit, mix_fit;

    if (!FM_film_look_isActive(look))
        return plan;
    curves_fit = !look->curves || body_has_rgb_curves || !(look->curves & ~1u);
    mix_fit = !look->mixed || !look->banded;
    if (!base_film_has_lut && !user_lut_active && !look->graded && curves_fit && mix_fit) {
        plan.isp_curves = (unsigned char)(look->curves != 0);
        plan.isp_mix = (unsigned char)(look->mixed != 0);
        plan.table_look = 0;
        return plan;
    }
    plan.table_look = 1;
    return plan;
}

static int look_grade_is_neutral(const struct FM_FilmLookParams *p)
{
    for (int z = 0; z < 3; ++z)
        if (p->grade_strength[z] || p->grade_light[z]) return 0;
    return 1;
}

int FM_film_look_params_isNeutral(const struct FM_FilmLookParams *p)
{
    if (!p)
        return 1;
    for (unsigned int ch = 0; ch < FM_FILM_GRADE_CURVES; ++ch)
        for (unsigned int i = 0; i < 5; ++i)
            if (p->curve[ch][i]) return 0;
    for (unsigned int b = 0; b < FM_FILM_GRADE_BANDS; ++b)
        for (unsigned int s = 0; s < 3; ++s)
            if (p->mix[b][s]) return 0;
    return look_grade_is_neutral(p);
}

/* Catmull-Rom through the five points, 1/72 of the range per unit. */
float FM_film_look_curve(const signed char c[5], float u)
{
    const float seg = u * 4.0f;
    int i = (int)seg;
    i = i < 0 ? 0 : i > 3 ? 3 : i;
    const float t = seg - (float)i;
    float p[4];
    p[0] = p[1] = p[2] = p[3] = 0.0f;
    for (int k = 0; k < 4; ++k) {
        const int at = i - 1 + k;
        if (at >= 0 && at < 5) p[k] = (float)at / 4.0f + (float)c[at] / 72.0f;
    }
    /* Past the ends the curve goes on straight, so flat points are exactly the identity. */
    if (i == 0) p[0] = 2.0f * p[1] - p[2];
    if (i == 3) p[3] = 2.0f * p[2] - p[1];
    const float y = 0.5f * (2.0f * p[1] + (p[2] - p[0]) * t +
        (2.0f * p[0] - 5.0f * p[1] + 4.0f * p[2] - p[3]) * t * t +
        (3.0f * p[1] - p[0] - 3.0f * p[2] + p[3]) * t * t * t);
    return y < 0.0f ? 0.0f : y > 1.0f ? 1.0f : y;
}

static short look_q12(float v) { return (short)(v * 4096.0f + (v < 0 ? -0.5f : 0.5f)); }

/* The bands' own colors, a quarter each, at 0 30 60 120 225 300 degrees. */
static const unsigned char look_band_rgb[FM_FILM_GRADE_BANDS][3] = {
    {4, 0, 0}, {4, 2, 0}, {4, 4, 0}, {0, 4, 0}, {0, 1, 4}, {4, 0, 4}
};

/* HUE 2 degrees, SAT 4 % and LUM 2 % of the band color's brightness per step; sine and cosine by series (30 degrees
 * at most). */
static void look_mix_bands(const struct FM_FilmLookParams *p, short out[FM_FILM_GRADE_BANDS][3])
{
    for (int b = 0; b < FM_FILM_GRADE_BANDS; ++b) {
        const unsigned char *const c = look_band_rgb[b];
        const float h = (float)p->mix[b][0] * 2.0f * 0.01745329f, sat = 1.0f + (float)p->mix[b][1] * 0.04f;
        out[b][0] = look_q12((1.0f - h * h * 0.5f + h * h * h * h / 24.0f) * sat);
        out[b][1] = look_q12(h * (1.0f - h * h / 6.0f) * sat);
        out[b][2] = (short)((c[0] + c[1] + c[2]) * p->mix[b][2] * 2048 / 300);
    }
}

/* The matrix that comes nearest to what the bands do to their own colors (least squares) and keeps grays: what each
 * band's color gains, times that band's row here, Q14. */
static void look_mix_matrix(const struct FM_FilmGrade *look, short out[9])
{
    static const short fit[FM_FILM_GRADE_BANDS][3] = {
        {6131, -3619, -2513},
        {4322, -402, -3920},
        {2513, 2814, -5327},
        {-3619, 6433, -2814},
        {-3418, -1206, 4624},
        {3619, -6433, 2814},
    };
    int sum[9];
    for (int b = 0; b < FM_FILM_GRADE_BANDS; ++b) {
        long long in[3], to[3];
        for (int i = 0; i < 3; ++i) in[i] = (long long)look_band_rgb[b][i] << 12;
        FM_film_mix_bands(look, in, to);
        for (int i = 0; i < 9; ++i) {
            int delta = ((int)(to[i / 3] - in[i / 3]) * fit[b][i % 3] + 32768) >> 16;
            sum[i] = b ? sum[i] + delta : delta;
        }
    }
    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col < 3; ++col) out[row * 3 + col] = (short)sum[row * 3 + col];
        out[row * 4] = (short)(4096 - out[row * 3 + (row + 1) % 3] - out[row * 3 + (row + 2) % 3]);
    }
}

static int look_unmix_matrix(const short m[9], short out[9])
{
    float f[9], c[9];
    for (int i = 0; i < 9; ++i) f[i] = (float)m[i] / 4096.0f;
    for (int r = 0; r < 3; ++r)
        for (int k = 0; k < 3; ++k) {
            const int r1 = (r + 1) % 3, r2 = (r + 2) % 3, k1 = (k + 1) % 3, k2 = (k + 2) % 3;
            c[k * 3 + r] = f[r1 * 3 + k1] * f[r2 * 3 + k2] - f[r1 * 3 + k2] * f[r2 * 3 + k1];
        }
    const float det = f[0] * c[0] + f[1] * c[3] + f[2] * c[6];
    if (det < 0.2f) return 0;
    for (int i = 0; i < 9; ++i) out[i] = look_q12(c[i] / det);
    return 1;
}

/* Whether the matrix misses the bands by more than MISS of the range somewhere, as the picture shows it (gamma 2):
 * on colors of half saturation at and between the bands. */
static int look_falls_short(const struct FM_FilmGrade *look)
{
    enum { ONE = 1 << 14, LOW = ONE / 4, SPAN = ONE / 2, MISS = 3 };      /* 3 of 255 */
    for (int h = 0; h < 2 * FM_FILM_GRADE_BANDS; ++h) {
        const unsigned char *const at_band = look_band_rgb[h / 2];
        const unsigned char *const next = look_band_rgb[(h + 1) / 2 % FM_FILM_GRADE_BANDS];
        long long in[3], want[3];
        for (int i = 0; i < 3; ++i) in[i] = LOW + SPAN / 8 * (at_band[i] + next[i]);
        FM_film_mix_bands(look, in, want);
        for (int i = 0; i < 3; ++i) {
            const long long got = (look->mix[3 * i] * in[0] + look->mix[3 * i + 1] * in[1] + look->mix[3 * i + 2] * in[2]) >> 12;
            const float miss = (float)(want[i] - got) / (float)ONE, at = (float)in[i] / (float)ONE;
            /* d(root x) = dx / (2 root x), squared: no root needed. */
            const float allowed = 2.0f * (float)MISS / 255.0f;
            if (miss * miss > allowed * allowed * at) return 1;
        }
    }
    return 0;
}

void FM_film_look_hue(int hue, float rgb[3])
{
    const float at = (float)(hue * FM_LOOK_HUE_DEGREES) / 60.0f;     /* sixths of the circle */
    for (int c = 0; c < 3; ++c) {
        float d = at - (float)(2 * c);
        if (d < 0) d = -d;
        if (d > 3) d = 6 - d;               /* distance from this channel's own hue */
        rgb[c] = d <= 1 ? 1 : d >= 2 ? 0 : 2 - d;
    }
}

static float look_smooth(float t) { return t <= 0 ? 0 : t >= 1 ? 1 : t * t * (3 - 2 * t); }

void FM_film_look_gradeWeights(const struct FM_FilmLookParams *p, float y, float weight[3])
{
    const float middle = 0.5f - (float)p->grade_balance * 0.02f;
    weight[0] = 1 - look_smooth(y / middle);
    weight[2] = look_smooth((y - middle) / (1 - middle));
    weight[1] = 1 - weight[0] - weight[2];
}

/* What each channel gains at a brightness 0..1. */
void FM_film_look_gradeGains(const struct FM_FilmLookParams *p, float y, float add[3])
{
    static const float luma_w[3] = {0.299f, 0.587f, 0.114f};
    float weight[3];
    FM_film_look_gradeWeights(p, y, weight);
    add[0] = add[1] = add[2] = 0;
    for (int z = 0; z < 3; ++z) {
        float tint[3];
        FM_film_look_hue(p->grade_hue[z], tint);
        const float gray = tint[0] * luma_w[0] + tint[1] * luma_w[1] + tint[2] * luma_w[2];
        for (int c = 0; c < 3; ++c)     /* a tint keeps the brightness */
            add[c] += weight[z] * ((tint[c] - gray) * (float)p->grade_strength[z] * 0.02f + (float)p->grade_light[z] * 0.012f);
    }
}

void FM_film_look_compile(const struct FM_FilmLookParams *p, struct FM_FilmGrade *out)
{
    volatile unsigned char *raw = (volatile unsigned char *)out;
    for (unsigned int i = 0; i < sizeof *out; ++i)
        raw[i] = 0;
    if (!p)
        return;

    for (unsigned int ch = 0; ch < FM_FILM_GRADE_CURVES; ++ch) {
        for (unsigned int i = 0; i < 5; ++i)
            if (p->curve[ch][i]) out->curves |= (unsigned char)(1u << ch);
        for (unsigned int k = 0; k < FM_FILM_GRADE_STEPS; ++k)
            out->tone[ch][k] = (unsigned short)(FM_film_look_curve(p->curve[ch], (float)k / 16.0f) * 16383.0f + 0.5f);
    }
    for (unsigned int b = 0; b < FM_FILM_GRADE_BANDS; ++b)
        for (unsigned int s = 0; s < 3; ++s)
            if (p->mix[b][s]) out->mixed = 1;
    look_mix_bands(p, out->band);
    look_mix_matrix(out, out->mix);
    if (!look_unmix_matrix(out->mix, out->unmix)) {      /* no way back from it: the table does it all */
        for (unsigned int i = 0; i < 9; ++i) out->mix[i] = 0;
        out->mix[0] = out->mix[4] = out->mix[8] = 4096;
        for (unsigned int i = 0; i < 9; ++i) out->unmix[i] = out->mix[i];
    }
    out->banded = (unsigned char)(out->mixed && look_falls_short(out));

    out->graded = (unsigned char)!look_grade_is_neutral(p);
    for (int k = 0; k < FM_FILM_GRADE_LEVELS; ++k) {
        float add[3];
        FM_film_look_gradeGains(p, (float)k / (float)(FM_FILM_GRADE_LEVELS - 1), add);
        for (int c = 0; c < 3; ++c) {
            const float v = add[c] * 16383.0f;
            out->grade[c][k] = out->graded ? (short)(v + (v < 0 ? -0.5f : 0.5f)) : 0;
        }
    }
    out->developed = 0;
}
