/* lib/films/picker/xpro3-200-xp4 (#2094's lib/films/xe4): added films on the X-E4 2.01 and the X-Pro3 2.00 (README.md). The recipes are the data an added film
 * substitutes in the stock builders (films.generated.c, from generate_xe4.py). The stock film stays
 * PROVIA; an added film is a film_choice_key (lib/films' shared choice), so no stored film value is
 * spent. */
#ifndef FILM_XE4_H
#define FILM_XE4_H

#ifdef XP4_FILMS_XPRO3
/* X-Pro3 2.00 (README.md "X-Pro3"): the X-E4's eight films on their X-E4 keys (NOSTALGIC NEGATIVE 0x20 .. CINESTILL 800T
 * DAY 0x27), so looks.c, recipes and SETTINGS.JSN name them alike on both bodies, and ETERNA BLEACH BYPASS (native on the
 * X-E4, not here) as key 0x28, shown first (right after ETERNA, as the X-E4's stock row). Then KO's film sims
 * (decomp/mods/ko-film-sims) on keys 0x29..0x30, a set of their own (film_body_xpro3.h FILM_BODY_SET_OF). */
#define XE4_FILM_COUNT 17           /* NOSTALGIC NEGATIVE .. KODAK GOLD 200, CINESTILL 800T DAY, ETERNA BLEACH BYPASS, then
                                       KO GOLD .. KO SUPERIA X-TRA: key order */
#define XE4_FILM_KO_FIRST 9         /* recipe index of KO GOLD, the first of KO's film sims */
#define XE4_FILM_FIRST 0x20
#define XE4_FILM_ORDER 8, 0, 1, 2, 3, 4, 5, 7, 6, 9, 10, 11, 12, 13, 14, 15, 16
#else
#define XE4_FILM_COUNT 8            /* NOSTALGIC NEGATIVE .. KODAK GOLD 200, CINESTILL 800T DAY: key order */
#define XE4_FILM_FIRST 0x20
/* The pickers' display order of the added films (lib/films' choice, menu-stock-choices' order): CINESTILL 800T DAY
 * (key 0x27, added last) right after CINESTILL 800T NIGHT (0x25). Positions -> key - XE4_FILM_FIRST. */
#define XE4_FILM_ORDER 0, 1, 2, 3, 4, 5, 7, 6
#endif
#define XE4_FILM_CARDS 10           /* card films (FUJIMOD/FILMS): not ported, rows hidden (no_cards.c) */
#define XE4_TONE_KNOTS 31           /* 1 + 3 * 10 cubic Bezier controls, u14, on the base's segments */

enum {
    XE4_KEEP_CURVE = 1,             /* the base film's stock tone curves */
    XE4_KEEP_LUMA = 2,              /* the base film's stock luma bands */
    XE4_HIGHLIGHT_LOWER = 4,        /* the film's look carries HIGHLIGHT -1 on top of the camera's (LEICA X) */
    XE4_LUT_FILM = 0x80             /* a LUT film row (lut_cards.c): plain stock PROVIA, the provider's table in the lookup */
};

struct xe4_film_recipe {
    unsigned char key;              /* the extra film_choice_key that selects the recipe */
    unsigned char base;             /* stored film value whose stock slot the film runs on (0 PROVIA) */
    unsigned char slot;             /* film_slot_for_stored(base): the profile slot the recipe applies to */
    unsigned char keep;             /* XE4_KEEP_* groups left to the base film's stock data, XE4_* bakes */
    unsigned char luma;             /* 1: luma bands below are enabled */
    unsigned char channels;         /* 1: points2 and points3 fill tone channels 2 and 3 */
    unsigned char segments[10];     /* the curve segments the knots are fitted on: the base's stock record header */
    unsigned char bounds[4];        /* luma-band edges 0..255 */
    short matrix[9];                /* RGB matrix, Q10, row order (a baked WB shift is in its columns) */
    short chroma[4];                /* chroma, Q10, store order: two diagonal, then two cross terms */
    short corrections[5];           /* luma-band corrections */
    unsigned short gains[5];        /* luma-band gains, 256 = 1.0 */
    unsigned short points[XE4_TONE_KNOTS];   /* tone channel 1 */
    unsigned short points2[XE4_TONE_KNOTS];  /* channels 2 and 3 when channels is set; else unused */
    unsigned short points3[XE4_TONE_KNOTS];
};

extern const struct xe4_film_recipe xe4_film_recipes[XE4_FILM_COUNT];

/* Processing's Highlight for a LEICA X build: the camera's HIGHLIGHT slider (profile +0x53 units, 8 = 0, 2 per whole
 * step, 4 = -2 the lowest) one step lower: the film's -1 plus the user's offset (FILM-LOOKS.md, additive). */
#ifdef XP4_FILM_HIGHLIGHT_STEP
/* X-Pro3 2.00: whole steps only; its band lookup 0x1f227f8 indexes 9 columns per code (the X-E4 0x1febde0 17). */
#define XE4_HIGHLIGHT_STEP XP4_FILM_HIGHLIGHT_STEP
#define XE4_HIGHLIGHT_LOWEST XP4_FILM_HIGHLIGHT_LOWEST
#else
#define XE4_HIGHLIGHT_STEP 2
#define XE4_HIGHLIGHT_LOWEST 4
#endif

/* The look of each added film (looks.c).
 * Baked (in the film, the hint text "(SIM ...)" names it; the user's stock rows start at 0 and add on top): WB shift
 * (in the matrix), COLOR (LEICA X's +2, in its matrix), HIGHLIGHT (processing.c). CLARITY, HIGHLIGHT ROLLOFF and
 * HALATION are PENDING on the X-E4 (no clarity stage bake, no rolloff or halation effect on the card yet): listed for
 * the other bodies' parity, not applied, not hinted. Defaults (written as real stock settings when the film is picked
 * by hand or a recipe loads it without naming the field; editable): WB mode / Kelvin, grain, COLOR CHROME / FX BLUE. */
#include "film_xe4_look.h"
/* The look of the film the camera has now (0: none, stock film or an added film without one). */
const struct xe4_film_look *film_xe4_current_look(void);

/* plate.c: the I.Q. picker's name plate for the film key the picker is on (an added film's own, else stock's). */
void film_xe4_plate_select(unsigned int key);

#endif
