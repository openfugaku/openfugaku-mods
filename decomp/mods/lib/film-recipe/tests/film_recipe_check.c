#include <stdio.h>

#include "fm_film_recipe.h"

#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

static int matrix(void)
{
    const short recipe[FM_FILM_MATRIX_VALUES] = { 1024, 0, 0, 0, 1024, 0, 0, 0, 1024 };
    const short signed_recipe[FM_FILM_MATRIX_VALUES] = { 1200, -150, -26, -99, 1100, 23, 5, -301, 1320 };
    short values[FM_FILM_MATRIX_VALUES];

    FM_film_matrix_substitute(values, recipe, 0, 0);
    CHECK(values[0] == 1024 && values[4] == 1024 && values[8] == 1024);
    FM_film_matrix_substitute(values, recipe, 1, 0);
    CHECK(values[0] == 0x400 && values[1] == 0 && values[2] == 0 && values[4] == 1024);
    FM_film_matrix_substitute(values, recipe, 0, 50);
    CHECK(values[0] == 512 && values[4] == 512 && values[8] == 512);
    FM_film_matrix_substitute(values, recipe, 1, 200);
    CHECK(values[0] == 2048 && values[4] == 2048);
    /* Division truncates toward zero, as stock's signed divide does. */
    FM_film_matrix_substitute(values, signed_recipe, 0, 158);
    CHECK(values[1] == -237 && values[2] == -41 && values[3] == -156 && values[7] == -475);
    values[0] = 7;
    FM_film_matrix_substitute(values, values, 0, 0);
    CHECK(values[0] == 7);
    return 0;
}

static int scale(void)
{
    static const unsigned short steps[10] = { 800, 632, 503, 400, 316, 251, 200, 158, 126, 100 };
    unsigned int step;

    CHECK(FM_film_matrix_scale_percent(6, 1, 0, 0) == 0);
    CHECK(FM_film_matrix_scale_percent(7, 0, 0, 0) == 0);
    for (step = 0; step < 10; step++)
        CHECK(FM_film_matrix_scale_percent(7, 1, step, 90) == steps[step]);
    CHECK(FM_film_matrix_scale_percent(7, 1, 10, 90) == 90);
    CHECK(FM_film_matrix_scale_percent(7, 1, 12, 91) == 91);
    CHECK(FM_film_matrix_scale_percent(7, 1, 13, 92) == 100);
    return 0;
}

static int chroma(void)
{
    const short recipe[FM_FILM_CHROMA_VALUES] = { 1100, -40, 25, 990 };
    long long out[FM_FILM_CHROMA_VALUES];

    FM_film_chroma_base(out, recipe);
    CHECK(out[0] == 1100 && out[1] == 25 && out[2] == 990 && out[3] == -40);
    return 0;
}

static int luma(void)
{
    const unsigned char bounds[FM_FILM_LUMA_EDGES] = { 16, 64, 160, 240 };
    const short corrections[FM_FILM_LUMA_BANDS] = { -3, 0, 2, 5, -1 };
    const unsigned short gains[FM_FILM_LUMA_BANDS] = { 256, 260, 250, 300, 128 };
    unsigned char enable = 9, edges[FM_FILM_LUMA_EDGES];
    unsigned short pairs[2 * FM_FILM_LUMA_BANDS];
    unsigned int i;

    FM_film_luma_bands(&enable, edges, pairs, 1, bounds, corrections, gains);
    CHECK(enable == 1);
    for (i = 0; i < FM_FILM_LUMA_EDGES; i++)
        CHECK(edges[i] == bounds[i]);
    for (i = 0; i < FM_FILM_LUMA_BANDS; i++)
        CHECK(pairs[2 * i] == (unsigned short)corrections[i] && pairs[2 * i + 1] == gains[i]);
    FM_film_luma_bands(&enable, edges, pairs, 0, bounds, corrections, gains);
    CHECK(enable == 0);
    return 0;
}

static int tone(void)
{
    const unsigned short knots[4] = { 0, 4000, 9000, 16383 };
    const unsigned short at[4] = { 0, 512, 400, 3 };
    const unsigned short moved[4] = { 99, 256, 500, 2 };
    unsigned short out[5] = { 1, 1, 1, 1, 0xbeef };

    FM_film_tone_knots(out, knots, 4);
    CHECK(out[0] == 0 && out[1] == 4000 && out[2] == 9000 && out[3] == 16383 && out[4] == 0xbeef);
    FM_film_tone_rescale(out, at, moved, 4);
    /* at 0 keeps the point; else out * moved / at, rounded to nearest. */
    CHECK(out[0] == 0 && out[1] == 2000 && out[2] == 11250 && out[3] == 10922 && out[4] == 0xbeef);
    return 0;
}

static int plan_eq(struct FM_LookPlan p, unsigned char isp_curves, unsigned char isp_mix, unsigned char table_look)
{
    return p.isp_curves == isp_curves && p.isp_mix == isp_mix && p.table_look == table_look;
}

static int look_plan(void)
{
    struct FM_FilmGrade look = {0};

    /* NULL and neutral look -> {0, 0, 0}. */
    CHECK(!FM_film_look_isActive(NULL));
    CHECK(!FM_film_look_isActive(&look));
    CHECK(plan_eq(FM_LookPipeline_plan(0, 0, 1, NULL), 0, 0, 0));
    CHECK(plan_eq(FM_LookPipeline_plan(0, 0, 1, &look), 0, 0, 0));
    CHECK(plan_eq(FM_LookPipeline_plan(1, 1, 0, &look), 0, 0, 0));

    /* PROVIA (base=0, user=0) + master curve (bit 0) on XPP (rgb=1) and EXR II (rgb=0) -> ISP fusion {1, 0, 0}. */
    look.curves = 1;
    CHECK(FM_film_look_isActive(&look));
    CHECK(plan_eq(FM_LookPipeline_plan(0, 0, 1, &look), 1, 0, 0));
    CHECK(plan_eq(FM_LookPipeline_plan(0, 0, 0, &look), 1, 0, 0));

    /* PROVIA + R-channel curve (curves=2): XPP (rgb=1) -> ISP fusion {1, 0, 0}; EXR II (rgb=0) -> table {0, 0, 1}. */
    look.curves = 2;
    CHECK(plan_eq(FM_LookPipeline_plan(0, 0, 1, &look), 1, 0, 0));
    CHECK(plan_eq(FM_LookPipeline_plan(0, 0, 0, &look), 0, 0, 1));
    look.curves = 1 | 4; /* master + G */
    CHECK(plan_eq(FM_LookPipeline_plan(0, 0, 1, &look), 1, 0, 0));
    CHECK(plan_eq(FM_LookPipeline_plan(0, 0, 0, &look), 0, 0, 1));

    /* PROVIA + mild mix (mixed=1, banded=0) -> ISP fusion {0, 1, 0}. */
    look.curves = 0;
    look.mixed = 1;
    look.banded = 0;
    CHECK(FM_film_look_isActive(&look));
    CHECK(plan_eq(FM_LookPipeline_plan(0, 0, 1, &look), 0, 1, 0));
    CHECK(plan_eq(FM_LookPipeline_plan(0, 0, 0, &look), 0, 1, 0));

    /* PROVIA + banded mix (mixed=1, banded=1) -> table {0, 0, 1}. */
    look.banded = 1;
    CHECK(plan_eq(FM_LookPipeline_plan(0, 0, 1, &look), 0, 0, 1));
    CHECK(plan_eq(FM_LookPipeline_plan(0, 0, 0, &look), 0, 0, 1));

    /* PROVIA + curve + mild mix -> ISP fusion {1, 1, 0}. */
    look.curves = 1;
    look.mixed = 1;
    look.banded = 0;
    CHECK(plan_eq(FM_LookPipeline_plan(0, 0, 1, &look), 1, 1, 0));
    CHECK(plan_eq(FM_LookPipeline_plan(0, 0, 0, &look), 1, 1, 0));
    look.curves = 8; /* B channel */
    CHECK(plan_eq(FM_LookPipeline_plan(0, 0, 1, &look), 1, 1, 0));
    CHECK(plan_eq(FM_LookPipeline_plan(0, 0, 0, &look), 0, 0, 1));

    /* PROVIA + grading (graded=1) -> table {0, 0, 1}, even with curves + mild mix set. */
    look.curves = 1;
    look.mixed = 1;
    look.banded = 0;
    look.graded = 1;
    CHECK(FM_film_look_isActive(&look));
    CHECK(plan_eq(FM_LookPipeline_plan(0, 0, 1, &look), 0, 0, 1));
    CHECK(plan_eq(FM_LookPipeline_plan(0, 0, 0, &look), 0, 0, 1));

    /* Built-in LUT film (base=1, e.g. Nostalgic Neg.) + curve + mild mix -> table {0, 0, 1}. */
    look.graded = 0;
    CHECK(plan_eq(FM_LookPipeline_plan(1, 0, 1, &look), 0, 0, 1));
    CHECK(plan_eq(FM_LookPipeline_plan(1, 0, 0, &look), 0, 0, 1));

    /* User LUT (user=1) + curve + mild mix -> table {0, 0, 1}. */
    CHECK(plan_eq(FM_LookPipeline_plan(0, 1, 1, &look), 0, 0, 1));
    CHECK(plan_eq(FM_LookPipeline_plan(1, 1, 1, &look), 0, 0, 1));

    return 0;
}

static int look_compile(void)
{
    struct FM_FilmLookParams p = {0};
    struct FM_FilmGrade look;

    CHECK(sizeof(struct FM_FilmLookParams) == 48);

    /* Neutral params produce inactive look with identity tone/mix/unmix and developed == 0. */
    CHECK(FM_film_look_params_isNeutral(NULL));
    CHECK(FM_film_look_params_isNeutral(&p));
    look.developed = 1;
    FM_film_look_compile(&p, &look);
    CHECK(!look.curves && !look.mixed && !look.graded && !look.banded && !look.developed);
    CHECK(!FM_film_look_isActive(&look));
    for (int ch = 0; ch < FM_FILM_GRADE_CURVES; ++ch) {
        CHECK(look.tone[ch][0] == 0);
        CHECK(look.tone[ch][8] == 8192);
        CHECK(look.tone[ch][16] == 16383);
    }
    CHECK(look.mix[0] == 4096 && look.mix[4] == 4096 && look.mix[8] == 4096);
    CHECK(look.mix[1] == 0 && look.mix[2] == 0 && look.mix[3] == 0);
    CHECK(look.unmix[0] == 4096 && look.unmix[4] == 4096 && look.unmix[8] == 4096);
    for (int b = 0; b < FM_FILM_GRADE_BANDS; ++b)
        CHECK(look.band[b][0] == 4096 && look.band[b][1] == 0 && look.band[b][2] == 0);

    /* Hue and balance alone are still neutral (do nothing). */
    p.grade_hue[0] = 25;
    p.grade_hue[1] = 60;
    p.grade_hue[2] = 100;
    p.grade_balance = -7;
    CHECK(FM_film_look_params_isNeutral(&p));
    FM_film_look_compile(&p, &look);
    CHECK(!look.graded && !look.developed && !FM_film_look_isActive(&look));
    for (int c = 0; c < 3; ++c)
        for (int k = 0; k < FM_FILM_GRADE_LEVELS; ++k)
            CHECK(look.grade[c][k] == 0);

    /* Master RGB curve (midtone +18 -> +18/72 = +0.25 -> 0.75 * 16383 = 12287). */
    p = (struct FM_FilmLookParams){0};
    p.curve[0][2] = 18;
    CHECK(!FM_film_look_params_isNeutral(&p));
    FM_film_look_compile(&p, &look);
    CHECK(look.curves == 1u && !look.mixed && !look.graded && !look.banded && !look.developed);
    CHECK(look.tone[0][8] == 12287);
    CHECK(look.tone[1][8] == 8192);
    CHECK(plan_eq(FM_LookPipeline_plan(0, 0, 0, &look), 1, 0, 0));

    /* Per-channel R curve (curve[1]). */
    p = (struct FM_FilmLookParams){0};
    p.curve[1][1] = -9; /* at u=0.25: 0.25 - 9/72 = 0.125 -> 2048 */
    CHECK(!FM_film_look_params_isNeutral(&p));
    FM_film_look_compile(&p, &look);
    CHECK(look.curves == 2u && !look.mixed && !look.graded && !look.developed);
    CHECK(look.tone[1][4] == 2048);
    CHECK(look.tone[0][4] == 4096);
    CHECK(plan_eq(FM_LookPipeline_plan(0, 0, 1, &look), 1, 0, 0));
    CHECK(plan_eq(FM_LookPipeline_plan(0, 0, 0, &look), 0, 0, 1));

    /* Mild mix (uniform saturation boost across all bands fits matrix closely -> banded=0). */
    p = (struct FM_FilmLookParams){0};
    for (int b = 0; b < FM_FILM_GRADE_BANDS; ++b)
        p.mix[b][1] = 2; /* +8% sat on every band */
    CHECK(!FM_film_look_params_isNeutral(&p));
    FM_film_look_compile(&p, &look);
    CHECK(!look.curves && look.mixed && !look.banded && !look.graded && !look.developed);
    CHECK(look.mix[0] > 4096 && look.mix[4] > 4096 && look.mix[8] > 4096);
    /* Each row sums to 4096 so grays stay gray. */
    CHECK(look.mix[0] + look.mix[1] + look.mix[2] == 4096);
    CHECK(look.mix[3] + look.mix[4] + look.mix[5] == 4096);
    CHECK(look.mix[6] + look.mix[7] + look.mix[8] == 4096);
    CHECK(plan_eq(FM_LookPipeline_plan(0, 0, 1, &look), 0, 1, 0));

    /* Banded mix (strong single-band red shift misses 3x3 matrix -> banded=1). */
    p = (struct FM_FilmLookParams){0};
    p.mix[0][0] = 15;
    p.mix[0][1] = 15;
    p.mix[0][2] = 15;
    CHECK(!FM_film_look_params_isNeutral(&p));
    FM_film_look_compile(&p, &look);
    CHECK(!look.curves && look.mixed && look.banded && !look.graded && !look.developed);
    CHECK(plan_eq(FM_LookPipeline_plan(0, 0, 1, &look), 0, 0, 1));

    /* Singular/near-singular matrix fallback (strong desaturation across all bands -> det < 0.2 -> identity mix/unmix). */
    p = (struct FM_FilmLookParams){0};
    for (int b = 0; b < FM_FILM_GRADE_BANDS; ++b)
        p.mix[b][1] = -15;
    FM_film_look_compile(&p, &look);
    CHECK(look.mixed && look.banded && !look.developed);
    CHECK(look.mix[0] == 4096 && look.mix[4] == 4096 && look.mix[8] == 4096);
    CHECK(look.unmix[0] == 4096 && look.unmix[4] == 4096 && look.unmix[8] == 4096);

    /* Color grading (shadows red tint at strength 10, balance 0): y=0 gets full shadow weight. */
    p = (struct FM_FilmLookParams){0};
    p.grade_hue[0] = 0;       /* red: tint = {1, 0, 0}, gray = 0.299 */
    p.grade_strength[0] = 10; /* scale = 0.20 */
    p.grade_balance = 0;
    CHECK(!FM_film_look_params_isNeutral(&p));
    FM_film_look_compile(&p, &look);
    CHECK(!look.curves && !look.mixed && look.graded && !look.banded && !look.developed);
    /* At y=0: R += (1 - 0.299)*0.20*16383 = 2296.9 -> 2297; G/B += -0.299*0.20*16383 = -979.7 -> -980. */
    CHECK(look.grade[0][0] == 2297);
    CHECK(look.grade[1][0] == -980);
    CHECK(look.grade[2][0] == -980);
    /* At y=1: shadow weight is 0. */
    CHECK(look.grade[0][FM_FILM_GRADE_LEVELS - 1] == 0);
    CHECK(look.grade[1][FM_FILM_GRADE_LEVELS - 1] == 0);
    CHECK(look.grade[2][FM_FILM_GRADE_LEVELS - 1] == 0);
    CHECK(plan_eq(FM_LookPipeline_plan(0, 0, 1, &look), 0, 0, 1));

    /* Color grading light-only counts as non-neutral. */
    p = (struct FM_FilmLookParams){0};
    p.grade_light[2] = 5; /* +0.06 * 16383 = 982.98 -> 983 at y=1 */
    CHECK(!FM_film_look_params_isNeutral(&p));
    FM_film_look_compile(&p, &look);
    CHECK(look.graded && !look.developed);
    CHECK(look.grade[0][FM_FILM_GRADE_LEVELS - 1] == 983);
    CHECK(look.grade[1][FM_FILM_GRADE_LEVELS - 1] == 983);
    CHECK(look.grade[2][FM_FILM_GRADE_LEVELS - 1] == 983);
    CHECK(look.grade[0][0] == 0);

    return 0;
}

int main(void)
{
    if (matrix() || scale() || chroma() || luma() || tone() || look_plan() || look_compile())
        return 1;
    puts("ok");
    return 0;
}
