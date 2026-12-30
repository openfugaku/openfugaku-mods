/* X-Processor Pro: the data an added film substitutes in the stock builders
 * (lib/film-engine/xpp/README.md). The body's own films are lib/films/xt20/films.generated.c, from
 * lib/films/picker/xpp/generate.py. */
#ifndef FILM_XT20_H
#define FILM_XT20_H

#define XT20_FILM_COUNT 7
#define XT20_FILM_CARDS 10          /* card films (FUJIMOD/FILMS) after the added films */

/* keep: groups a card film leaves to the stock processing beneath it (lib/films' xpp/cards.c).
 * The built-in recipes keep nothing. XT20_KEEP_SLOT leaves the stock film slot (PROVIA's)
 * instead of slot 9, and the hooks then act on that slot. */
enum { XT20_KEEP_MATRIX = 1, XT20_KEEP_CHROMA = 2, XT20_KEEP_CURVE = 4, XT20_KEEP_LUMA = 8,
       XT20_KEEP_SLOT = 16, XT20_KEEP_LIVE_CHANNELS = 32 };
/* Not a group: a flag in `keep` (the struct's size is fixed by the card-film layout check). The film itself
 * carries HIGHLIGHT TONE -1 on top of the camera's setting (LEICA X; processing.c, XPP_FILM_TONE_SHAPE). */
enum { XT20_HIGHLIGHT_LOWER = 64 };

struct xt20_film_recipe {
    unsigned char value;            /* film-sims-x100f's stored film value (bank0 +0x124) */
    unsigned char highlight_family; /* 0: stock; else the Highlight/Shadow curve family */
    unsigned char luma;             /* 1: luma bands below are enabled */
    unsigned char channels;         /* 1: points2 and points3 fill tone slots 2 and 3 */
    unsigned char bounds[4];        /* luma-band edges 0..255 */
    short matrix[9];                /* RGB matrix, Q10, row order */
    short chroma[4];                /* chroma, Q10, store order: two diagonal, then two cross terms */
    short corrections[5];           /* luma-band corrections */
    unsigned short gains[5];        /* luma-band gains, 256 = 1.0 */
    unsigned short points[28];      /* tone curve, u14, segments 2,2,3,4,5,5,5,6,6 */
    unsigned short points2[28];     /* tone slots 2 and 3 when channels is set; else unused */
    unsigned short points3[28];
    unsigned char keep;             /* XT20_KEEP_* (the generated tables leave these two 0 but LEICA X's) */
    unsigned char base;             /* with XT20_KEEP_SLOT: the stored film value whose stock slot it keeps; 0: the build's own */
};

#endif
