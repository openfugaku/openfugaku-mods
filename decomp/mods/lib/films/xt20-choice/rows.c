#include "fm_film_list_rows.h"
#include "film_body_xt20.h"

/* Picker order. Filter groups keep their parent row and every variant together. */
const struct film_row film_rows_of_body[] = {
    { "PROVIA", {0}, 1, {0}, 1, 0 },
    { "Velvia", {3}, 1, {3}, 1, 0 },
    { "ASTIA", {1}, 1, {1}, 1, 0 },
    { "CLASSIC CHROME", {13}, 1, {0x0e}, 1, 0 },
    { "PRO Neg. Hi", {12}, 1, {0x0d}, 1, 0 },
    { "PRO Neg. Std", {11}, 1, {0x0c}, 1, 0 },
    { "ACROS", {20, 21, 22, 23}, 4, {0x0f, 0x10, 0x11, 0x12, 0x13}, 5, 0 },
    { "MONOCHROME", {FM_FILM_MONOCHROME_IDS}, 4, {7, 8, 9, 10, 11}, 5, 0 },
    { "SEPIA", {5}, 1, {5}, 1, 0 },
#define BUILTIN_ROW(index, id, name) { 0, {id}, 1, {FILM_BODY_FIRST + index}, 1, 1 },
    FILM_BODY_BUILTINS(BUILTIN_ROW)
#undef BUILTIN_ROW
};

const unsigned int film_rows_of_body_count = sizeof film_rows_of_body / sizeof film_rows_of_body[0];
_Static_assert(sizeof film_rows_of_body / sizeof film_rows_of_body[0] == 9 + FILM_BODY_COUNT,
               "Every X-Processor Pro film needs a picker row");
