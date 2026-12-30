/* The X-Pro3 2.00 film rows (lib/films/picker/xpp/visibility.c): its FILM SIMULATION picker in stock order (keys from
 * lib/menu-stock-choices/film-xt3/xpro3-200-xp4/film.c: ACROS 0x11 and MONOCHROME 7 open their filters 0x12..0x15 and 8..0xb,
 * which the Q list holds inline in STD, Ye, R, G order: 0x12 0x14 0x13 0x15 and 8 0xa 9 0xb). The X-E4 rows without
 * ETERNA BLEACH BYPASS: ACROS is key 0x11 here (X-E4 0x12). Labels and IDs (lib/films/names.c) follow the emulator
 * picker (lane 4, XPRO3-STATUS.md). The nine added films (lib/films/picker/xpro3-200-xp4, keys from FILM_BODY_FIRST 0x20; CINESTILL 800T
 * DAY, key 0x27, after NIGHT; ETERNA BLEACH BYPASS, key 0x28, first) stand before ACROS, as in the lists (film-xt3/xpro3-200-xp4
 * EXTRAS_AT), with the X-E4 IDs (EBB 16, NOSTALGIC 17, REALA ACE 18), the X70 SD card file numbers of the same looks
 * (LEICA X 213, SUPERIA 400 204, PORTRA 400 206, CINESTILL 800T NIGHT 214, KODAK GOLD 200 215) and, for CINESTILL 800T
 * DAY, 216, the first ID for a film a body adds (FM_FILM_BODY_IDS; lib/films/picker/xpro3-200-xp4/films.generated.json). */
#include "fm_film_list_rows.h"
#include "film_body_xpro3.h"

#define ADDED(n) (FILM_BODY_FIRST + (n))

const struct film_row film_rows_of_body[] = {
    { "PROVIA/STANDARD", {0}, 1, {0x0}, 1 },
    { "Velvia/VIVID", {3}, 1, {0x3}, 1 },
    { "ASTIA/SOFT", {1}, 1, {0x1}, 1 },
    { "CLASSIC CHROME", {13}, 1, {0xe}, 1 },
    { "PRO Neg. Hi", {12}, 1, {0xd}, 1 },
    { "PRO Neg. Std", {11}, 1, {0xc}, 1 },
    { "CLASSIC Neg.", {15}, 1, {0xf}, 1 },
    { "ETERNA/CINEMA", {14}, 1, {0x10}, 1 },
    { "ETERNA BLEACH BYPASS", {16}, 1, {ADDED(8)}, 1, 1 },
    { "NOSTALGIC NEGATIVE", {17}, 1, {ADDED(0)}, 1, 1 },
    { "REALA ACE", {18}, 1, {ADDED(1)}, 1, 1 },
    { "LEICA X", {213}, 1, {ADDED(2)}, 1, 1 },
    { "SUPERIA 400", {204}, 1, {ADDED(3)}, 1, 1 },
    { "PORTRA 400", {206}, 1, {ADDED(4)}, 1, 1 },
#ifdef FILM_BODY_FOLD_INTO
    { "CINESTILL 800T", {214, 216}, 2, {ADDED(5), ADDED(7)}, 2, 1 },   /* NIGHT and DAY: one row opening both (menu-stock-choices fold) */
#else
    { "CINESTILL 800T NIGHT", {214}, 1, {ADDED(5)}, 1, 1 },
    { "CINESTILL 800T DAY", {216}, 1, {ADDED(7)}, 1, 1 },
#endif
    { "KODAK GOLD 200", {215}, 1, {ADDED(6)}, 1, 1 },
    /* KO's film sims (decomp/mods/ko-film-sims, set 1): rows only while that mod has registered its set. */
    { "KO GOLD", {217}, 1, {ADDED(9)}, 1, 1 },
    { "KO ULTRAMAX", {218}, 1, {ADDED(10)}, 1, 1 },
    { "KO E100", {219}, 1, {ADDED(11)}, 1, 1 },
    { "KO PORTRA", {220}, 1, {ADDED(12)}, 1, 1 },
    { "KO C200", {221}, 1, {ADDED(13)}, 1, 1 },
    { "KO PRO 400H", {222}, 1, {ADDED(14)}, 1, 1 },
    { "KO 100", {223}, 1, {ADDED(15)}, 1, 1 },
    { "KO SUPERIA X-TRA", {224}, 1, {ADDED(16)}, 1, 1 },
    { "ACROS", {20, 21, 22, 23}, 4, {0x11, 0x12, 0x14, 0x13, 0x15}, 5 },
    { "MONOCHROME", {7, 9, 8, 10}, 4, {0x7, 0x8, 0xa, 0x9, 0xb}, 5 },
    { "SEPIA", {5}, 1, {0x5}, 1 },
};
const unsigned int film_rows_of_body_count = sizeof film_rows_of_body / sizeof film_rows_of_body[0];
typedef char film_rows_cover_added[FILM_BODY_COUNT == 17 ? 1 : -1];
