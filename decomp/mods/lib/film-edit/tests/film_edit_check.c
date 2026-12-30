#include "fm_film_edit.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static int row_sum(const struct film_recipe *r, int row)
{
    return r->matrix[row * 3] + r->matrix[row * 3 + 1] + r->matrix[row * 3 + 2];
}

int main(void)
{
    const struct film_recipe base = FM_FilmEdit_provia;
    assert(focal_film_edit_value(&base, FILM_CONTROL_COLOR_WARMTH, 0) == 0);
    assert(focal_film_edit_value(&base, FILM_CONTROL_COLOR_HUE, 0) == 0);
    assert(focal_film_edit_value(&base, FILM_CONTROL_CHANNEL_RED, 0) == 0);
    assert(focal_film_edit_value(&base, FILM_CONTROL_CHANNEL_BLUE, 0) == 0);
    assert(focal_film_edit_value(&base, FILM_CONTROL_COLOR_SATURATION, 0) == 0);

    struct film_recipe warm = base;
    assert(focal_film_edit_adjust_value(&warm, FILM_CONTROL_COLOR_WARMTH, 0, 5));
    assert(focal_film_edit_value(&warm, FILM_CONTROL_COLOR_WARMTH, 0) == 25);
    assert(memcmp(&warm, &base, sizeof warm));

    struct film_recipe hue = base;
    assert(focal_film_edit_adjust_value(&hue, FILM_CONTROL_COLOR_HUE, 0, 5));
    assert(focal_film_edit_value(&hue, FILM_CONTROL_COLOR_HUE, 0) == 5);
    assert(memcmp(hue.chroma, base.chroma, sizeof hue.chroma));

    /* +5 red and blue channel gain raises both row sums to 1450. */
    struct film_recipe tint = base;
    assert(focal_film_edit_adjust_value(&tint, FILM_CONTROL_CHANNEL_RED, 0, 5));
    assert(focal_film_edit_adjust_value(&tint, FILM_CONTROL_CHANNEL_BLUE, 0, 5));
    assert(row_sum(&tint, 0) == 1450 && row_sum(&tint, 1) == 1024 && row_sum(&tint, 2) == 1450);
    assert(focal_film_edit_value(&tint, FILM_CONTROL_CHANNEL_RED, 0) == 5);
    assert(focal_film_edit_value(&tint, FILM_CONTROL_CHANNEL_BLUE, 0) == 5);

    /* A linked curve knot (point 6, knot 2) steps its three points by 96. */
    struct film_recipe curve = base;
    assert(focal_film_edit_adjust_value(&curve, FILM_CONTROL_CURVE_LINKED_POINT, 6, 1));
    for (int i = 0; i < FILM_CURVE_POINT_COUNT; ++i) {
        const int moved = i >= 5 && i <= 7 ? 96 : 0;
        assert(curve.points[i] == base.points[i] + moved);
    }
    /* A luma band shift steps corrections[band] by 8. */
    struct film_recipe luma = base;
    assert(focal_film_edit_adjust_value(&luma, FILM_CONTROL_TONE_BAND_SHIFT, 2, -1));
    for (int i = 0; i < 5; ++i)
        assert(luma.corrections[i] == base.corrections[i] + (i == 2 ? -8 : 0));

    /* A neutral profile can be supplied explicitly; the explicit controls
     * match the defaults for the PROVIA neutral. */
    assert(focal_film_edit_value_with(&warm, &FM_FilmEdit_provia,
                                      FILM_CONTROL_COLOR_WARMTH, 0) == 25);
    assert(focal_film_edit_values_equal_with(&warm, &warm, &FM_FilmEdit_provia,
                                             FILM_EDITOR_GROUP_COLOR));

    struct film_recipe copy = base;
    FM_FilmEdit_copyGroup(&copy, &warm, FM_FILM_GROUP_CHROMA);
    assert(!memcmp(copy.chroma, warm.chroma, sizeof copy.chroma));
    assert(memcmp(copy.chroma, base.chroma, sizeof copy.chroma));

    puts("film-edit: all tests passed");
    return 0;
}
