#include "fm_film_isp_snapshot.h"
#include "target/fm_film_look.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

static void check(int cond, const char *what, int line)
{
    if (!cond) {
        fprintf(stderr, "FAIL line %d: %s\n", line, what);
        failures++;
    }
}

#define CHECK(cond) check((cond), #cond, __LINE__)

int main(void)
{
    struct FM_FilmIspSnapshot snap;
    const short matrix[9] = { 1024, -12, 8, -20, 1050, -6, 15, -30, 1040 };
    const short chroma[4] = { 980, 1010, -45, 32 };
    const unsigned char bounds[4] = { 32, 96, 160, 224 };
    const short corrections[5] = { -10, -4, 0, 6, 12 };
    const unsigned short gains[5] = { 240, 250, 256, 264, 280 };
    unsigned short points[28];
    unsigned short points2[28];
    unsigned short points3[28];
    FM_FilmLook look;
    int preview_with_recipe = -1;
    const struct xt20_film_recipe *ov;

    for (unsigned int i = 0; i < 28u; ++i) {
        points[i] = (unsigned short)(i * 500u);
        points2[i] = (unsigned short)(i * 480u + 10u);
        points3[i] = (unsigned short)(i * 520u + 20u);
    }

    /* Before any record: liveSnapshot returns 0 and zeroes out. */
    memset(&snap, 0xa5, sizeof snap);
    CHECK(FM_FilmIsp_liveSnapshot(NULL) == 0);
    CHECK(FM_FilmIsp_liveSnapshot(&snap) == 0);
    CHECK(snap.valid == 0u);
    CHECK(snap.film_value == 0u);
    CHECK(snap.matrix[0] == 0);
    CHECK(FM_FilmIsp_editorOverride(&preview_with_recipe) == NULL);
    CHECK(preview_with_recipe == 0);
    FM_FilmIsp_setEditorOverride(NULL, 1);
    FM_FilmIsp_clearEditorOverride();

    /* Recording NULL arrays must not validate the snapshot. */
    FM_FilmIsp_recordMatrix(1, NULL);
    FM_FilmIsp_recordChroma(1, NULL);
    FM_FilmIsp_recordCurve(1, NULL);
    FM_FilmIsp_recordLuma(1, 1, NULL, corrections, gains);
    FM_FilmIsp_recordLuma(1, 1, bounds, NULL, gains);
    FM_FilmIsp_recordLuma(1, 1, bounds, corrections, NULL);
    CHECK(FM_FilmIsp_liveSnapshot(&snap) == 0);

    /* Record matrix/curve/chroma/luma and verify identical readback. */
    FM_FilmIsp_recordMatrix(3u, matrix);
    FM_FilmIsp_recordChroma(3u, chroma);
    FM_FilmIsp_recordCurve(3u, points);
    CHECK(FM_FilmIsp_liveSnapshot(&snap) == 0 && snap.valid == 0u);     /* not all of it yet */
    FM_FilmIsp_recordLuma(3u, 1u, bounds, corrections, gains);

    memset(&snap, 0, sizeof snap);
    CHECK(FM_FilmIsp_liveSnapshot(&snap) == 1);
    CHECK(snap.valid == 1u);
    CHECK(snap.film_value == 3u);
    CHECK(snap.luma_on == 1u);
    CHECK(memcmp(snap.matrix, matrix, sizeof matrix) == 0);
    CHECK(memcmp(snap.chroma, chroma, sizeof chroma) == 0);
    CHECK(memcmp(snap.bounds, bounds, sizeof bounds) == 0);
    CHECK(memcmp(snap.corrections, corrections, sizeof corrections) == 0);
    CHECK(memcmp(snap.gains, gains, sizeof gains) == 0);
    CHECK(memcmp(snap.points, points, sizeof points) == 0);

    /* Unsigned 13-bit stock chroma registers (e.g. 8150 == -42) sign-extend cleanly. */
    {
        const short raw_chroma[4] = { 1076, 1399, 8150, 111 };
        FM_FilmIsp_recordChroma(3u, raw_chroma);
        CHECK(FM_FilmIsp_liveSnapshot(&snap) == 1);
        CHECK(snap.chroma[0] == 1076);
        CHECK(snap.chroma[1] == 1399);
        CHECK(snap.chroma[2] == -42);
        CHECK(snap.chroma[3] == 111);
        FM_FilmIsp_recordChroma(3u, chroma);
    }

    /* Another film's build is no mix of the two, and a build over no stock film's values is nobody's. */
    FM_FilmIsp_recordMatrix(4u, matrix);
    CHECK(FM_FilmIsp_liveSnapshot(&snap) == 0);
    FM_FilmIsp_recordChroma(4u, chroma);
    FM_FilmIsp_recordCurve(4u, points);
    FM_FilmIsp_recordLuma(4u, 0u, bounds, corrections, gains);
    CHECK(FM_FilmIsp_liveSnapshot(&snap) == 1 && snap.film_value == 4u && !snap.luma_on);
    FM_FilmIsp_recordMatrix(FM_FILM_ISP_NO_STOCK_FILM, matrix);
    FM_FilmIsp_recordChroma(FM_FILM_ISP_NO_STOCK_FILM, chroma);
    FM_FilmIsp_recordCurve(FM_FILM_ISP_NO_STOCK_FILM, points);
    FM_FilmIsp_recordLuma(FM_FILM_ISP_NO_STOCK_FILM, 1u, bounds, corrections, gains);
    CHECK(FM_FilmIsp_liveSnapshot(&snap) == 0);

    /* Editor override set/toggle/clear behavior. */
    memset(&look, 0, sizeof look);
    look.recipe.value = 15u;
    look.recipe.luma = 1u;
    look.recipe.channels = 1u;
    memcpy(look.recipe.matrix, matrix, sizeof matrix);
    memcpy(look.recipe.chroma, chroma, sizeof chroma);
    memcpy(look.recipe.bounds, bounds, sizeof bounds);
    memcpy(look.recipe.corrections, corrections, sizeof corrections);
    memcpy(look.recipe.gains, gains, sizeof gains);
    memcpy(look.recipe.points, points, sizeof points);
    memcpy(look.recipe.points2, points2, sizeof points2);
    memcpy(look.recipe.points3, points3, sizeof points3);

    FM_FilmIsp_setEditorOverride(&look, 0);
    preview_with_recipe = 99;
    ov = FM_FilmIsp_editorOverride(&preview_with_recipe);
    CHECK(ov != NULL);
    CHECK(preview_with_recipe == 0);
    CHECK(memcmp(ov, &look.recipe, sizeof look.recipe) == 0);
    CHECK(FM_FilmIsp_editorOverride(NULL) == ov);

    /* Toggle preview_with_recipe to 1 and modify matrix; verify copy semantics. */
    look.recipe.matrix[0] = 2000;
    CHECK(ov->matrix[0] == 1024);
    FM_FilmIsp_setEditorOverride(&look, 1);
    CHECK(ov->matrix[0] == 1024);       /* a builder may still read the one before */
    ov = FM_FilmIsp_editorOverride(&preview_with_recipe);
    CHECK(ov != NULL);
    CHECK(preview_with_recipe == 1);
    CHECK(ov->matrix[0] == 2000);
    CHECK(memcmp(ov, &look.recipe, sizeof look.recipe) == 0);

    /* Clear via clearEditorOverride and verify flag clears cleanly. */
    FM_FilmIsp_clearEditorOverride();
    preview_with_recipe = 1;
    CHECK(FM_FilmIsp_editorOverride(&preview_with_recipe) == NULL);
    CHECK(preview_with_recipe == 0);

    /* Setting via setEditorOverride(NULL, ...) also clears. */
    FM_FilmIsp_setEditorOverride(&look, 1);
    CHECK(FM_FilmIsp_editorOverride(&preview_with_recipe) != NULL);
    CHECK(preview_with_recipe == 1);
    FM_FilmIsp_setEditorOverride(NULL, 1);
    CHECK(FM_FilmIsp_editorOverride(&preview_with_recipe) == NULL);
    CHECK(preview_with_recipe == 0);

    if (failures) {
        fprintf(stderr, "isp_snapshot_check: %d failure(s)\n", failures);
        return 1;
    }
    puts("isp_snapshot_check: ok");
    return 0;
}
