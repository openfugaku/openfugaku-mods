#include <stddef.h>
#include "fm_recipe_codes.h"

static const char *const film_names[] = {
    "Provia", "Velvia", "Astia", "Pro Neg. Hi", "Pro Neg. Std",
    "Monochrome STD", "Monochrome Yellow", "Monochrome Red", "Monochrome Green", "Sepia",
    "Classic Chrome", "Acros", "Acros Yellow", "Acros Red", "Acros Green",
    "Eterna", "Classic Negative", "Eterna Bleach", "Nostalgic Negative", "Reala Ace",
    "LEICA X", "Neutral", "Positive Film",
};
enum { FILMS = sizeof film_names / sizeof *film_names };

/* Other spellings, read only. */
static const struct { const char *name; unsigned char code; } film_aliases[] = {
    {"Standard", 1}, {"Vivid", 2}, {"Soft", 3}, {"Monochrome", 6}, {"Monochrome Ye", 7}, {"Monochrome R", 8},
    {"Monochrome G", 9}, {"Acros (approx.)", 12}, {"Acros Ye", 13}, {"Acros R", 14}, {"Acros G", 15},
    {"Eterna Cinema", 16}, {"Classic Neg.", 17}, {"Classic Negative X70", 17}, {"Eterna Bleach Bypass", 18},
    {"Bleach Bypass", 18}, {"Nostalgic Neg.", 19}, {"213LEICA.JSN", 21},
};

/* The next letter or digit in lower case, 0 at the end. */
static char next(const char **text)
{
    char c;
    while ((c = **text)) {
        ++*text;
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) return c;
    }
    return 0;
}
static bool same(const char *a, const char *b)
{
    char x;
    do {
        x = next(&a);
        if (x != next(&b)) return false;
    } while (x);
    return true;
}

int FM_RecipeCode_film(const char *name)
{
    unsigned int i;
    if (!name) return FM_RECIPE_CODE_NONE;
    for (i = 0; i < FILMS; ++i) if (same(name, film_names[i])) return (int)i + 1;
    for (i = 0; i < sizeof film_aliases / sizeof *film_aliases; ++i)
        if (same(name, film_aliases[i].name)) return film_aliases[i].code;
    return FM_RECIPE_CODE_NONE;
}
bool FM_RecipeCode_isFilm(int code) { return code >= 1 && code <= FILMS; }
const char *FM_RecipeCode_filmName(int code) { return FM_RecipeCode_isFilm(code) ? film_names[code - 1] : NULL; }

static const unsigned short white_balances[] = {
    2, 4, 0x8006, 0x8001, 0x8002, 0x8003, 6, 8, 0x8008, 0x8009, FM_RECIPE_CODE_KELVIN, 0x8020, 0x8021, 0x800a,
};
static const unsigned short noise_reductions[] = {     /* -4 to +4 */
    0x8000, 0x7000, 0x4000, 0x3000, 0x2000, 0x1000, 0x0000, 0x6000, 0x5000,
};
enum { MODES = sizeof white_balances / sizeof *white_balances, STEPS = 4 };

int FM_RecipeCode_whiteBalance(int mode)
{
    return mode >= 0 && mode < MODES ? white_balances[mode] : FM_RECIPE_CODE_NONE;
}
int FM_RecipeCode_noiseReduction(int steps)
{
    return noise_reductions[(steps < -STEPS ? -STEPS : steps > STEPS ? STEPS : steps) + STEPS];
}
int FM_RecipeCode_whiteBalanceMode(int code, int none)
{
    int i;
    for (i = 0; i < MODES; ++i) if (white_balances[i] == code) return i;
    return none;
}
int FM_RecipeCode_noiseReductionSteps(int code, int none)
{
    int i;
    for (i = 0; i <= 2 * STEPS; ++i) if (noise_reductions[i] == code) return i - STEPS;
    return none;
}

static bool end(const unsigned int *row, unsigned int mark)
{
    return row[0] == mark && row[1] == mark && row[2] == mark && row[3] == mark;
}
const unsigned int *FM_RecipeCode_row(const unsigned int *table, int index)
{
    int i;
    if (!table || index < 0 || index >= FM_RECIPE_ROWS) return NULL;
    for (i = 0; i <= index; ++i, table += 4)
        if (end(table, 0xffffu) || end(table, 0xffffffffu)) return NULL;
    return table - 4;
}
bool FM_RecipeCode_atRow(const unsigned int *table, int index, int *code)
{
    const unsigned int *row = FM_RecipeCode_row(table, index);
    if (!row || row[3] == FM_RECIPE_ROW_EMPTY) return false;
    *code = (int)row[3];
    return true;
}
int FM_RecipeCode_rowOf(const unsigned int *table, int code)
{
    int i;
    if (!table) return FM_RECIPE_CODE_NONE;
    for (i = 0; i < FM_RECIPE_ROWS && !end(table, 0xffffu) && !end(table, 0xffffffffu); ++i, table += 4)
        if (table[3] != FM_RECIPE_ROW_EMPTY && (int)table[3] == code) return i;
    return FM_RECIPE_CODE_NONE;
}
