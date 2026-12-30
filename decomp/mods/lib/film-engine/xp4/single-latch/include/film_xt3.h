/* lib/films/xt3: added films on the X-T3 5.11. The recipes are the data an added film
 * substitutes in the stock builders (films.generated.c, from lib/films/picker/xpp/generate.py).
 * The stock film stays PROVIA; an added film is a film_choice_key (lib/films' shared choice),
 * so no stored film value is spent. */
#ifndef FILM_XT3_H
#define FILM_XT3_H

#define XT3_FILM_COUNT 5
#define XT3_FILM_CARDS 10           /* card films (FUJIMOD/FILMS) after the five */
#define XT3_TONE_KNOTS 31           /* 1 + 3 * 10 cubic Bezier controls, u14 */

/* A card film runs on the stock slot of its base (slot below) and keeps that film's stock
 * processing for every group its file does not give: these bits leave a group to the stock
 * result. The built-in recipes keep nothing. */
enum { XT3_KEEP_MATRIX = 1, XT3_KEEP_CHROMA = 2, XT3_KEEP_CURVE = 4, XT3_KEEP_LUMA = 8 };

/* The tone curves are on the stock segments 3,3,4,5,6,6,6,7,6,6 (the header of every stock film
 * record in the curve registry), so a recipe carries knots only. */
struct xt3_film_recipe {
    unsigned char key;              /* the extra film_choice_key that selects the recipe */
    unsigned char highlight_family; /* 0: stock; else the Highlight/Shadow curve family */
    unsigned char luma;             /* 1: luma bands below are enabled */
    unsigned char channels;         /* 1: points2 and points3 fill tone channels 2 and 3 */
    unsigned char bounds[4];        /* luma-band edges 0..255 */
    short matrix[9];                /* RGB matrix, Q10, row order */
    short chroma[4];                /* chroma, Q10, store order: two diagonal, then two cross terms */
    short corrections[5];           /* luma-band corrections */
    unsigned short gains[5];        /* luma-band gains, 256 = 1.0 */
    unsigned short points[XT3_TONE_KNOTS];   /* tone channel 1 */
    unsigned short points2[XT3_TONE_KNOTS];  /* channels 2 and 3 when channels is set; else unused */
    unsigned short points3[XT3_TONE_KNOTS];
    unsigned char keep;             /* XT3_KEEP_*: groups left to the stock result (card films) */
    unsigned char slot;             /* the stock film slot the builds run on; 0 (PROVIA's) for the added films */
};

extern const struct xt3_film_recipe xt3_film_recipes[XT3_FILM_COUNT];

/* A film bracket frame's slot: frame `ordinal`'s own film, never the one live view has. */
unsigned int FM_FilmXt3_bracketSlot(unsigned int out, unsigned int stored, unsigned int ordinal);

#endif
