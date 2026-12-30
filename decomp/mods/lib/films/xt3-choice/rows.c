/* The X-T3 5.11's film rows (lib/films/picker/xpp/visibility.c): its FILM SIMULATION picker in stock order
 * (keys from lib/menu-stock-choices/film-xt3/menu_tables.json: ACROS 0x10 and MONOCHROME 7 open
 * their filters 0x11..0x14 and 8..0xb, which the Q list holds inline in STD, Ye, R, G order),
 * then the five added films (lib/films/xt3-choice, keys from FILM_BODY_FIRST). Labels are the
 * picker's names. IDs: lib/films/names.c. */
#include "fm_film_list_rows.h"
#include "film_body_xt3.h"

#define ADDED(n) (FILM_BODY_FIRST + (n))
const struct film_row film_rows_of_body[] = {
    { "PROVIA/STANDARD", {0}, 1, {0x0}, 1 },
    { "Velvia/VIVID", {3}, 1, {0x3}, 1 },
    { "ASTIA/SOFT", {1}, 1, {0x1}, 1 },
    { "CLASSIC CHROME", {13}, 1, {0xe}, 1 },
    { "PRO Neg. Hi", {12}, 1, {0xd}, 1 },
    { "PRO Neg. Std", {11}, 1, {0xc}, 1 },
    { "ETERNA/CINEMA", {14}, 1, {0xf}, 1 },
    { "ACROS", {20, 21, 22, 23}, 4, {0x10, 0x11, 0x13, 0x12, 0x14}, 5 },
    { "MONOCHROME", {7, 9, 8, 10}, 4, {0x7, 0x8, 0xa, 0x9, 0xb}, 5 },
    { "SEPIA", {5}, 1, {0x5}, 1 },
    { "CLASSIC Neg.", {15}, 1, {ADDED(0)}, 1, 1 },
    { "ETERNA BLEACH BYPASS", {16}, 1, {ADDED(1)}, 1, 1 },
    { "NOSTALGIC Neg.", {17}, 1, {ADDED(2)}, 1, 1 },
    { "REALA ACE", {18}, 1, {ADDED(3)}, 1, 1 },
    { "Neutral", {19}, 1, {ADDED(4)}, 1, 1 },
};
const unsigned int film_rows_of_body_count = sizeof film_rows_of_body / sizeof film_rows_of_body[0];
typedef char film_rows_cover_added[FILM_BODY_COUNT == 5 ? 1 : -1];
