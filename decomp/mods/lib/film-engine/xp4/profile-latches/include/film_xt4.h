/* lib/films/xt4: added films on the X-T4 2.12. The recipes are the data an added film
 * substitutes in the stock builders (films.generated.c, from lib/films/picker/xpp/generate.py).
 * The stock film stays PROVIA; an added film is a film_choice_key (lib/films' shared choice),
 * so no stored film value is spent. The X-T4 ships Classic Neg., ETERNA and ETERNA BLEACH
 * BYPASS, so they are not among the four added films. */
#ifndef FILM_XT4_H
#define FILM_XT4_H

#define XT4_FILM_COUNT 4
#define XT4_FILM_CARDS 10           /* card films (FUJIMOD/FILMS) after the added films */
#define XT4_TONE_KNOTS 31           /* 1 + 3 * 10 cubic Bezier controls, u14 (channel31 records) */

/* A recipe runs on the stock slot of its base, and may leave a group to the stock result for that
 * slot (a card film keeps what its file does not give): gate.c. The built-in recipes are PROVIA's
 * (base 0, slot 0) and keep nothing. */
enum { XT4_KEEP_MATRIX = 1, XT4_KEEP_CHROMA = 2, XT4_KEEP_CURVE = 4, XT4_KEEP_LUMA = 8 };

/* The X-T3's recipe layout (lib/films/picker/xpp/generate.py writes one form for both bodies), then the
 * base and what it keeps. The matrix reaches stock on both bodies (processing.c); the tone curves
 * (curve.c), the chroma row and the luma bands (chroma.c) where their builders are bound and
 * reviewed. films.generated.c gives no keep, base or slot, so the built-ins have 0 for each. */
struct xt4_film_recipe {
    unsigned char key;              /* the extra film_choice_key that selects the recipe */
    unsigned char highlight_family; /* 0: stock; else the Highlight/Shadow curve family */
    unsigned char luma;             /* 1: luma bands below are enabled */
    unsigned char channels;         /* 1: points2 and points3 fill tone channels 2 and 3 */
    unsigned char bounds[4];        /* luma-band edges 0..255 */
    short matrix[9];                /* RGB matrix, Q10, row order */
    short chroma[4];                /* chroma, Q10, store order: two diagonal, then two cross terms */
    short corrections[5];           /* luma-band corrections */
    unsigned short gains[5];        /* luma-band gains, 256 = 1.0 */
    unsigned short points[XT4_TONE_KNOTS];   /* tone channel 1 */
    unsigned short points2[XT4_TONE_KNOTS];  /* channels 2 and 3 when channels is set; else unused */
    unsigned short points3[XT4_TONE_KNOTS];
    unsigned char keep;             /* XT4_KEEP_*: groups left to the stock result */
    unsigned char base;             /* the stored film value stock computes the slot of */
    unsigned char slot;             /* the slot stock answers for base: the one the builds run on */
};

extern const struct xt4_film_recipe xt4_film_recipes[XT4_FILM_COUNT];

/* gate.c: which recipe the stages of a build take.
 * film_xt4_slot_latch: the slot computation's answer for the profile whose slot byte is
 * `slot_out`, after stock wrote the slot of recipe->base there. The recipe is latched when stock
 * answered recipe->slot; otherwise nothing is (film_sims_slot_refused). Returns what it latched.
 * film_xt4_recipe_for: the recipe the profile's last slot computation latched, while the profile
 * is on that recipe's slot in alternate mode 0; else 0.
 * film_xt4_replacing: the same, unless the recipe leaves the group (XT4_KEEP_*) to stock.
 * film_xt4_film_keyed: stock's film_image_diff for the profile: are its chroma and luma read
 * from the film-keyed tables (else one film-independent cfg row)? */
const struct xt4_film_recipe *film_xt4_slot_latch(unsigned char *slot_out, const struct xt4_film_recipe *recipe,
                                                  unsigned int active);
const struct xt4_film_recipe *film_xt4_recipe_for(const unsigned char *profile);
const struct xt4_film_recipe *film_xt4_replacing(const unsigned char *profile, unsigned int keep);
int film_xt4_film_keyed(const unsigned char *profile);

/* latch.c: recipes latched per key, a build's profile (processing.c) or a chroma build's task
 * (chroma.c). film_xt4_latch_set records the recipe (0: none) for a key, which must not be 0;
 * film_xt4_latch_get reads it back, 0 for a key with no entry; film_xt4_latch_take takes it and
 * clears it, answering 0 for a key with no entry. */
#define FILM_XT4_LATCHES 8          /* a power of two */
struct film_xt4_latch {
    const void *key;
    const struct xt4_film_recipe *recipe;
};
struct film_xt4_latches {
    struct film_xt4_latch entries[FILM_XT4_LATCHES];
    unsigned int next;
};
void film_xt4_latch_set(struct film_xt4_latches *latches, const void *key, const struct xt4_film_recipe *recipe);
const struct xt4_film_recipe *film_xt4_latch_get(struct film_xt4_latches *latches, const void *key);
int film_xt4_latch_take(struct film_xt4_latches *latches, const void *key, const struct xt4_film_recipe **recipe);

#endif
