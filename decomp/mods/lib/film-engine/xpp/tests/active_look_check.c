#include "fm_film_active_look.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The camera has no memory to give: every look must still be kept. */
static unsigned int malloc_calls;

void *x70_malloc(unsigned int bytes)
{
    malloc_calls++;
    (void)bytes;
    return NULL;
}

static int failures;

static void check(int cond, const char *what, int line)
{
    if (!cond) {
        fprintf(stderr, "FAIL line %d: %s\n", line, what);
        failures++;
    }
}

#define CHECK(cond) check((cond), #cond, __LINE__)

static struct FM_FilmGrade make_look(int seed, unsigned char curves, unsigned char mixed,
                                    unsigned char graded, unsigned char banded,
                                    unsigned char developed)
{
    struct FM_FilmGrade look;
    memset(&look, 0, sizeof look);
    for (int c = 0; c < FM_FILM_GRADE_CURVES; ++c)
        for (int s = 0; s < FM_FILM_GRADE_STEPS; ++s)
            look.tone[c][s] = (unsigned short)(seed * 100 + c * 20 + s);
    for (int i = 0; i < 9; ++i) {
        look.mix[i] = (short)(seed * 10 + i);
        look.unmix[i] = (short)(-seed * 10 - i);
    }
    for (int b = 0; b < FM_FILM_GRADE_BANDS; ++b)
        for (int k = 0; k < 3; ++k)
            look.band[b][k] = (short)(seed * 7 + b * 3 + k);
    for (int ch = 0; ch < 3; ++ch)
        for (int g = 0; g < FM_FILM_GRADE_LEVELS; ++g)
            look.grade[ch][g] = (short)(seed * 5 - ch * 10 + g);
    look.curves = curves;
    look.mixed = mixed;
    look.graded = graded;
    look.banded = banded;
    look.developed = developed;
    return look;
}

static int looks_match(const struct FM_FilmGrade *actual, const struct FM_FilmGrade *expected)
{
    if (!actual || !expected)
        return 0;
    if (actual->developed != 0u)
        return 0;
    struct FM_FilmGrade norm = *expected;
    norm.developed = 0u;
    return memcmp(actual, &norm, sizeof norm) == 0;
}

int main(void)
{
    struct FM_FilmGrade neutral = make_look(0, 0, 0, 0, 0, 1);
    struct FM_FilmGrade look1 = make_look(1, 1, 0, 0, 0, 1);
    struct FM_FilmGrade look2 = make_look(2, 0, 1, 0, 1, 1);
    struct FM_FilmGrade look3 = make_look(3, 0, 0, 1, 0, 1);
    struct FM_FilmGrade look4 = make_look(4, 3, 1, 1, 1, 1);
    struct FM_FilmGrade look5 = make_look(5, 0xf, 1, 1, 0, 1);
    uint32_t tok1, tok2, tok3, tok4, tok5, tok6;

    /* Initial state: inactive. */
    CHECK(FM_FilmActiveLook_isActive() == 0);
    CHECK(FM_FilmActiveLook_snapshot() == 0u);
    CHECK(FM_FilmActiveLook_resolve(0u) == NULL);
    CHECK(FM_FilmActiveLook_resolve(0x10u) == NULL);
    CHECK(FM_FilmActiveLook_live() == NULL);
    CHECK(malloc_calls == 0u);

    /* Clearing / neutral preview before any active look. */
    FM_FilmActiveLook_set(NULL);
    FM_FilmActiveLook_set(&neutral);
    FM_FilmActiveLook_setParams(NULL);
    {
        struct FM_FilmLookParams neutral_p;
        memset(&neutral_p, 0, sizeof neutral_p);
        FM_FilmActiveLook_setParams(&neutral_p);
    }
    FM_FilmActiveLook_setPreview(NULL);
    FM_FilmActiveLook_setPreview(&neutral);
    FM_FilmActiveLook_clearPreview();
    CHECK(FM_FilmActiveLook_isActive() == 0);
    CHECK(FM_FilmActiveLook_snapshot() == 0u);
    CHECK(FM_FilmActiveLook_live() == NULL);
    CHECK(malloc_calls == 0u);

    /* The first look that changes the picture. */
    FM_FilmActiveLook_set(&look1);
    CHECK(malloc_calls == 0u);
    CHECK(FM_FilmActiveLook_isActive() == 1);
    tok1 = FM_FilmActiveLook_snapshot();
    CHECK(tok1 != 0u);
    CHECK(looks_match(FM_FilmActiveLook_resolve(tok1), &look1));
    CHECK(looks_match(FM_FilmActiveLook_live(), &look1));
    CHECK(FM_FilmActiveLook_resolve(0u) == NULL);
    CHECK(FM_FilmActiveLook_resolve(0xffffffffu) == NULL);

    /* Preview override replaces live() without disturbing committed snapshot. */
    FM_FilmActiveLook_setPreview(&look2);
    CHECK(malloc_calls == 0u);
    CHECK(FM_FilmActiveLook_isActive() == 1);
    CHECK(FM_FilmActiveLook_snapshot() == tok1);
    CHECK(looks_match(FM_FilmActiveLook_resolve(tok1), &look1));
    CHECK(looks_match(FM_FilmActiveLook_live(), &look2));

    /* Second preview override swaps double-buffer slot. */
    FM_FilmActiveLook_setPreview(&look3);
    CHECK(looks_match(FM_FilmActiveLook_live(), &look3));
    CHECK(FM_FilmActiveLook_snapshot() == tok1);
    CHECK(looks_match(FM_FilmActiveLook_resolve(tok1), &look1));

    /* AF-L bypass: setPreview(NULL) makes live() NULL while committed remains active. */
    FM_FilmActiveLook_setPreview(NULL);
    CHECK(FM_FilmActiveLook_live() == NULL);
    CHECK(FM_FilmActiveLook_isActive() == 1);
    CHECK(FM_FilmActiveLook_snapshot() == tok1);
    CHECK(looks_match(FM_FilmActiveLook_resolve(tok1), &look1));

    /* Neutral preview behaves the same as bypass. */
    FM_FilmActiveLook_setPreview(&neutral);
    CHECK(FM_FilmActiveLook_live() == NULL);
    CHECK(FM_FilmActiveLook_isActive() == 1);
    CHECK(FM_FilmActiveLook_snapshot() == tok1);

    /* clearPreview restores live() to committed look1. */
    FM_FilmActiveLook_clearPreview();
    CHECK(looks_match(FM_FilmActiveLook_live(), &look1));
    CHECK(FM_FilmActiveLook_snapshot() == tok1);

    /* Burst safety: 4 distinct committed looks all remain resolvable. */
    FM_FilmActiveLook_set(&look2);
    tok2 = FM_FilmActiveLook_snapshot();
    FM_FilmActiveLook_set(&look3);
    tok3 = FM_FilmActiveLook_snapshot();
    FM_FilmActiveLook_set(&look4);
    tok4 = FM_FilmActiveLook_snapshot();

    CHECK(tok1 != 0u && tok2 != 0u && tok3 != 0u && tok4 != 0u);
    CHECK(tok1 != tok2 && tok1 != tok3 && tok1 != tok4);
    CHECK(tok2 != tok3 && tok2 != tok4 && tok3 != tok4);
    CHECK(looks_match(FM_FilmActiveLook_resolve(tok1), &look1));
    CHECK(looks_match(FM_FilmActiveLook_resolve(tok2), &look2));
    CHECK(looks_match(FM_FilmActiveLook_resolve(tok3), &look3));
    CHECK(looks_match(FM_FilmActiveLook_resolve(tok4), &look4));
    CHECK(looks_match(FM_FilmActiveLook_live(), &look4));

    /* 5th commit overwrites slot 0: tok1 expires to NULL, tok2..tok5 remain valid. */
    FM_FilmActiveLook_set(&look5);
    tok5 = FM_FilmActiveLook_snapshot();
    CHECK(tok5 != 0u && tok5 != tok1);
    CHECK(FM_FilmActiveLook_resolve(tok1) == NULL);
    CHECK(looks_match(FM_FilmActiveLook_resolve(tok2), &look2));
    CHECK(looks_match(FM_FilmActiveLook_resolve(tok3), &look3));
    CHECK(looks_match(FM_FilmActiveLook_resolve(tok4), &look4));
    CHECK(looks_match(FM_FilmActiveLook_resolve(tok5), &look5));
    CHECK(looks_match(FM_FilmActiveLook_live(), &look5));

    /* Clearing with NULL disables active/snapshot/live while in-flight tok5 still resolves. */
    FM_FilmActiveLook_set(NULL);
    CHECK(FM_FilmActiveLook_isActive() == 0);
    CHECK(FM_FilmActiveLook_snapshot() == 0u);
    CHECK(FM_FilmActiveLook_live() == NULL);
    CHECK(looks_match(FM_FilmActiveLook_resolve(tok2), &look2));
    CHECK(looks_match(FM_FilmActiveLook_resolve(tok5), &look5));

    /* Clearing with neutral look has the same behavior. */
    FM_FilmActiveLook_set(&look1);
    tok6 = FM_FilmActiveLook_snapshot();
    CHECK(tok6 != 0u);
    CHECK(FM_FilmActiveLook_resolve(tok2) == NULL);
    CHECK(looks_match(FM_FilmActiveLook_resolve(tok6), &look1));
    FM_FilmActiveLook_set(&neutral);
    CHECK(FM_FilmActiveLook_isActive() == 0);
    CHECK(FM_FilmActiveLook_snapshot() == 0u);
    CHECK(FM_FilmActiveLook_live() == NULL);
    CHECK(looks_match(FM_FilmActiveLook_resolve(tok6), &look1));

    /* Non-neutral curve, mix, and grade params activate and match compile(). */
    {
        struct FM_FilmLookParams neutral_p;
        struct FM_FilmLookParams p;
        struct FM_FilmGrade expected;
        uint32_t tok_a, tok_b;

        memset(&neutral_p, 0, sizeof neutral_p);
        memset(&p, 0, sizeof p);
        p.curve[0][1] = -10;
        p.curve[1][3] = 12;
        p.mix[0][0] = 5;
        p.mix[4][1] = -6;
        p.grade_hue[0] = 70;
        p.grade_strength[0] = 4;
        p.grade_light[0] = -2;
        p.grade_balance = 3;
        FM_film_look_compile(&p, &expected);

        FM_FilmActiveLook_setParams(&p);
        CHECK(malloc_calls == 0u);
        CHECK(FM_FilmActiveLook_isActive() == 1);
        tok_a = FM_FilmActiveLook_snapshot();
        CHECK(tok_a != 0u);
        CHECK(looks_match(FM_FilmActiveLook_resolve(tok_a), &expected));
        CHECK(looks_match(FM_FilmActiveLook_live(), &expected));

        /* A second distinct setParams produces a new token; neutral clears active
         * while the prior in-flight burst token remains resolvable. */
        p.grade_strength[0] = 6;
        FM_film_look_compile(&p, &expected);
        FM_FilmActiveLook_setParams(&p);
        tok_b = FM_FilmActiveLook_snapshot();
        CHECK(tok_b != 0u && tok_b != tok_a);
        CHECK(looks_match(FM_FilmActiveLook_resolve(tok_b), &expected));

        FM_FilmActiveLook_setParams(&neutral_p);
        CHECK(FM_FilmActiveLook_isActive() == 0);
        CHECK(FM_FilmActiveLook_snapshot() == 0u);
        CHECK(FM_FilmActiveLook_live() == NULL);
        CHECK(looks_match(FM_FilmActiveLook_resolve(tok_b), &expected));
    }

    CHECK(malloc_calls == 0u);

    if (failures) {
        fprintf(stderr, "active_look_check: %d failure(s)\n", failures);
        return 1;
    }
    printf("active_look_check: ok\n");
    return 0;
}
