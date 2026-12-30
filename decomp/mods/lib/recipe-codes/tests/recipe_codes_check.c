#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "fm_recipe_codes.h"

int main(void)
{
    static const struct { const char *name; int code; } spelled[] = {
        {"PRO Neg. Hi", 4}, {"pro-neg std", 5}, {"Monochrome", 6}, {"Monochrome+Ye", 7}, {"Monochrome + R", 8},
        {"ACROS+G", 15}, {"Classic Neg", 17}, {"Eterna Bleach Bypass", 18}, {"ETERNA / Cinema", 16},
        {"Nostalgic Neg", 19}, {"213LEICA.JSN", 21}, {"Soft", 3},
        {"", -1}, {"Provi", -1}, {"Provia 2", -1}, {"Classic", -1}, {"205MYFILM.JSN", -1},
    };
    static const unsigned int rows[] = {
        3, 0, 0, 40, 0, 0, 0, FM_RECIPE_ROW_EMPTY, 7, 0, 0, 0xffff, 8, 0, 0, (unsigned)-20,
        0xffff, 0xffff, 0xffff, 0xffff, 9, 0, 0, 100,
    };
    static const unsigned int wide[] = {1, 1, 1, 5, 0xffffffffu, 0xffffffffu, 0xffffffffu, 0xffffffffu};
    unsigned int i;
    int code, v;
    for (code = 1; FM_RecipeCode_isFilm(code); ++code) {
        assert(FM_RecipeCode_film(FM_RecipeCode_filmName(code)) == code);
        for (v = 1; v < code; ++v) assert(strcmp(FM_RecipeCode_filmName(v), FM_RecipeCode_filmName(code)));
    }
    assert(code == FM_RECIPE_FILM_POSITIVE_FILM + 1 && !FM_RecipeCode_filmName(0) && !FM_RecipeCode_filmName(code));
    for (i = 0; i < sizeof spelled / sizeof *spelled; ++i) assert(FM_RecipeCode_film(spelled[i].name) == spelled[i].code);
    assert(FM_RecipeCode_film(0) == -1);

    for (v = 0; v < 14; ++v) assert(FM_RecipeCode_whiteBalanceMode(FM_RecipeCode_whiteBalance(v), -1) == v);
    assert(FM_RecipeCode_whiteBalance(0) == 2 && FM_RecipeCode_whiteBalance(10) == FM_RECIPE_CODE_KELVIN);
    assert(FM_RecipeCode_whiteBalance(-1) == -1 && FM_RecipeCode_whiteBalance(14) == -1);
    assert(FM_RecipeCode_whiteBalanceMode(3, 77) == 77);
    for (v = -4; v <= 4; ++v) assert(FM_RecipeCode_noiseReductionSteps(FM_RecipeCode_noiseReduction(v), 9) == v);
    assert(FM_RecipeCode_noiseReduction(-9) == 0x8000 && FM_RecipeCode_noiseReduction(9) == 0x5000);
    assert(FM_RecipeCode_noiseReduction(0) == 0x2000 && FM_RecipeCode_noiseReductionSteps(1, 9) == 9);

    assert(FM_RecipeCode_rowOf(rows, 40) == 0 && FM_RecipeCode_rowOf(rows, 0xffff) == 2 && FM_RecipeCode_rowOf(rows, -20) == 3);
    assert(FM_RecipeCode_rowOf(rows, 100) == -1 && FM_RecipeCode_rowOf(rows, FM_RECIPE_ROW_EMPTY) == -1);
    assert(FM_RecipeCode_rowOf(0, 1) == -1 && FM_RecipeCode_rowOf(wide, 5) == 0 && FM_RecipeCode_rowOf(wide, -1) == -1);
    assert(FM_RecipeCode_row(rows, 1) == rows + 4 && !FM_RecipeCode_row(rows, 4) && !FM_RecipeCode_row(rows, -1));
    assert(FM_RecipeCode_atRow(rows, 3, &v) && v == -20 && !FM_RecipeCode_atRow(rows, 1, &v) && !FM_RecipeCode_atRow(wide, 1, &v));
    puts("recipe codes ok");
    return 0;
}
