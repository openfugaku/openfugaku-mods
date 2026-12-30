/* The codes Fujifilm's remote protocol gives film simulations, white balances
 * and noise reduction. X-Processor Pro and later cameras hold them in the last
 * column of each setting's conversion table. A code means the same on every
 * body; which row holds it does not. */
#ifndef FM_RECIPE_CODES_H
#define FM_RECIPE_CODES_H

#include <stdbool.h>
#include <stdint.h>

#define FM_RECIPE_CODE_NONE (-1)

/* ---- films ---- */

enum FM_RecipeFilmCode {
    FM_RECIPE_FILM_MONOCHROME = 6, FM_RECIPE_FILM_MONOCHROME_LAST = 9,
    FM_RECIPE_FILM_ACROS = 12, FM_RECIPE_FILM_ACROS_LAST = 15,
    FM_RECIPE_FILM_CLASSIC_NEGATIVE = 17, FM_RECIPE_FILM_ETERNA_BLEACH = 18,
    FM_RECIPE_FILM_NOSTALGIC_NEGATIVE = 19, FM_RECIPE_FILM_REALA_ACE = 20,
    /* Fujifilm gives these no code: ours. */
    FM_RECIPE_FILM_LEICA_X = 21, FM_RECIPE_FILM_NEUTRAL = 22, FM_RECIPE_FILM_POSITIVE_FILM = 23,
};
/* The film a recipe names. Letters and digits count, case does not. */
int FM_RecipeCode_film(const char *name);
/* The name recipe files give it; NULL for another code. */
const char *FM_RecipeCode_filmName(int code);
/* Films in code order from 1: false after the last. */
bool FM_RecipeCode_isFilm(int code);

/* ---- white balance and noise reduction ---- */

/* `mode` is the recipe schema's white_balance less one: 0 AUTO, 10 K, 13 CUSTOM 3. */
#define FM_RECIPE_CODE_KELVIN 0x8007
int FM_RecipeCode_whiteBalance(int mode);
/* Steps -4 to +4; a step outside them is the nearest. */
int FM_RecipeCode_noiseReduction(int steps);
/* The way back: the mode or steps of a code, or `none`. */
int FM_RecipeCode_whiteBalanceMode(int code, int none);
int FM_RecipeCode_noiseReductionSteps(int code, int none);

/* ---- conversion tables ---- */

/* Rows of four words, ended by a row of 0xffff or 0xffffffff; the last word is
 * the code. A row's index is the key the setting's menu uses. */
#define FM_RECIPE_ROWS 48
#define FM_RECIPE_ROW_EMPTY 0x7ffffffeu     /* a row without a code */
/* Row `index`, or NULL past the table's end. A NULL table has no rows. */
const unsigned int *FM_RecipeCode_row(const unsigned int *table, int index);
/* The row's code in *code; false when there is none. */
bool FM_RecipeCode_atRow(const unsigned int *table, int index, int *code);
/* The first row that holds the code, or FM_RECIPE_CODE_NONE. */
int FM_RecipeCode_rowOf(const unsigned int *table, int code);

#endif
