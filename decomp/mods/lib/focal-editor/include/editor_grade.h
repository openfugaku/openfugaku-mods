/* COLOR GRADING: a tint and a brightness each for the shadows, midtones and highlights. */
#ifndef FM_FOCAL_EDITOR_GRADE_H
#define FM_FOCAL_EDITOR_GRADE_H

#include "fm_film_recipe.h"
#include <stdint.h>

enum { FM_ED_GRADE_ZONES = 3, FM_ED_GRADE_HUES = FM_LOOK_HUES, FM_ED_GRADE_HUE_KEY = 5, FM_ED_GRADE_MAX = 10 };
/* A hue is 3 degrees: one click of a dial; a key goes on to the next 15. */

struct FM_EditorGrade {
    int8_t hue[FM_ED_GRADE_ZONES];          /* 0..119, 3 degrees each from red */
    int8_t strength[FM_ED_GRADE_ZONES];     /* 0..10 */
    int8_t light[FM_ED_GRADE_ZONES];        /* -10..+10 */
    int8_t balance;                         /* -10..+10: where shadows end and highlights begin */
};

int FM_EditorGrade_isNeutral(const struct FM_EditorGrade *g);
/* The hue as a full color, 0..1. */
void FM_EditorGrade_hue(int hue, float rgb[3]);
/* How much of each zone a brightness 0..1 is; the three add up to 1. */
void FM_EditorGrade_weights(const struct FM_EditorGrade *g, float y, float weight[FM_ED_GRADE_ZONES]);
/* Grades one display color 0..1 in place. */
void FM_EditorGrade_apply(const struct FM_EditorGrade *g, float rgb[3]);
/* The grading's share of the values a look is made of. */
void FM_EditorGrade_params(const struct FM_EditorGrade *g, struct FM_FilmLookParams *out);

#endif
