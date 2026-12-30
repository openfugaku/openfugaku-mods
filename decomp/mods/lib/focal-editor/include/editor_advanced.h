/* ADVANCED: tone curves (RGB, R, G, B) and color mix, and the look they develop with. */
#ifndef FM_FOCAL_EDITOR_ADVANCED_H
#define FM_FOCAL_EDITOR_ADVANCED_H

#include "fm_film_recipe.h"
#include <stdint.h>

enum { FM_ED_ADV_CHANNELS = 4, FM_ED_ADV_POINTS = 5, FM_ED_ADV_BANDS = 6, FM_ED_ADV_SLIDERS = 3,
       FM_ED_ADV_CURVE_MAX = 30, FM_ED_ADV_MIX_MAX = 15 };

struct FM_EditorAdvanced {
    int8_t curve[FM_ED_ADV_CHANNELS][FM_ED_ADV_POINTS];  /* BLACKS..WHITES, -30..+30 */
    int8_t mix[FM_ED_ADV_BANDS][FM_ED_ADV_SLIDERS];      /* red, orange, yellow, green, blue, magenta x
                                                          * HUE, SAT, LUM, -15..+15 */
};

int FM_EditorAdvanced_isNeutral(const struct FM_EditorAdvanced *a);
/* The curve's output 0..1 at input u 0..1, as the screen draws it. */
float FM_EditorAdvanced_curve(const int8_t points[FM_ED_ADV_POINTS], float u);
struct FM_EditorGrade;
/* Both edits as the values a look is made of (lib/film-recipe, which has the arithmetic). */
void FM_EditorLook_params(const struct FM_EditorAdvanced *a, const struct FM_EditorGrade *g, struct FM_FilmLookParams *out);
/* The look the camera develops with. It has one color matrix: the six bands' moves are fitted to it (least squares),
 * so a move of one color also moves its neighbors and, the other way, its opposite. Grays never move. */
void FM_EditorLook_make(const struct FM_EditorAdvanced *a, const struct FM_EditorGrade *g, struct FM_FilmGrade *out);

#endif
