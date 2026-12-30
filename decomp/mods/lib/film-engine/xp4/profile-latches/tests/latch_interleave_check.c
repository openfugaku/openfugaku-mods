/* Host check of lib/films/xt4 latch.c with another core's work forced between any two of its memory accesses.
 *
 * latch.c is compiled into this file with its atomic operations wrapped: before the n-th of the call under test, a
 * whole latch operation of another build runs, as if on another core. Each case runs for every n, so every point of
 * the call is tried. The other builds use new keys, and there are enough of them to take over every entry. The order
 * in which two cores see each other's stores is not modelled here; latch.c's comment argues that. */
#include <stdio.h>
#include <stdlib.h>

#include "film_xt4.h"

static void step(void);
#define __atomic_load_n(address, order) (step(), __atomic_load_n(address, order))
#define __atomic_store_n(address, value, order) (step(), __atomic_store_n(address, value, order))
#define __atomic_exchange_n(address, value, order) (step(), __atomic_exchange_n(address, value, order))
#define __atomic_fetch_add(address, value, order) (step(), __atomic_fetch_add(address, value, order))
#define __atomic_compare_exchange_n(address, expected, value, weak, success, failure) \
    (step(), __atomic_compare_exchange_n(address, expected, value, weak, success, failure))
#include "../latch.c"

const struct xt4_film_recipe xt4_film_recipes[XT4_FILM_COUNT];
#define MINE (&xt4_film_recipes[0])
#define NEW (&xt4_film_recipes[1])
#define OTHER (&xt4_film_recipes[2])

enum { OTHERS = FILM_XT4_LATCHES };
static struct film_xt4_latches latches;
static char keys[1 + OTHERS + FILM_XT4_LATCHES];
#define KEY ((const void *)&keys[0])
#define OTHER_KEY(n) ((const void *)&keys[1 + (n)])

static int steps_left;              /* accesses until the other core runs; negative: it does not run (again) */

static void step(void)
{
    unsigned int n;

    if (steps_left < 0 || steps_left-- > 0)
        return;
    for (n = 0; n < OTHERS; n++)
        film_xt4_latch_set(&latches, OTHER_KEY(n), OTHER);
}

static void check(int ok, const char *what, int at)
{
    if (!ok) {
        fprintf(stderr, "latch: %s, with the other core's builds before access %d\n", what, at);
        exit(1);
    }
}

/* A full table with KEY's entry in the middle of it. */
static void fill(void)
{
    unsigned int n;

    latches = (struct film_xt4_latches){0};
    for (n = 0; n < FILM_XT4_LATCHES; n++)
        film_xt4_latch_set(&latches, n == FILM_XT4_LATCHES / 2 ? KEY : &keys[1 + OTHERS + n], MINE);
}

/* The other builds read their own recipe or, once an entry is taken over again, none. */
static void check_others(const char *what, int at)
{
    unsigned int n;

    for (n = 0; n < OTHERS; n++) {
        const struct xt4_film_recipe *recipe = film_xt4_latch_get(&latches, OTHER_KEY(n));

        check(!recipe || recipe == OTHER, what, at);
    }
}

int main(void)
{
    const struct xt4_film_recipe *recipe;
    int at, ran = 1;

    for (at = 0; ran; at++) {
        fill();
        steps_left = at;
        recipe = film_xt4_latch_get(&latches, KEY);
        ran = steps_left < 0;
        steps_left = -1;
        check(!recipe || recipe == MINE, "a get answered another key's recipe", at);
        check(ran || recipe == MINE, "a get alone answers its recipe", at);
    }
    check(at > 2, "the get was interrupted", at);
    for (at = 0, ran = 1; ran; at++) {
        fill();
        steps_left = at;
        film_xt4_latch_set(&latches, KEY, NEW);
        ran = steps_left < 0;
        steps_left = -1;
        recipe = film_xt4_latch_get(&latches, KEY);
        check(!recipe || recipe == NEW, "a set left its key another recipe", at);
        check_others("a set wrote its recipe into another key's entry", at);
    }
    check(at > 2, "the set was interrupted", at);
    for (at = 0, ran = 1; ran; at++) {
        fill();
        steps_left = at;
        if (!film_xt4_latch_take(&latches, KEY, &recipe))
            check(!recipe, "a take without an entry answers none", at);
        ran = steps_left < 0;
        steps_left = -1;
        check(!recipe || recipe == MINE, "a take answered another key's recipe", at);
        recipe = film_xt4_latch_get(&latches, OTHER_KEY(OTHERS - 1));
        check(!ran || recipe == OTHER, "a take cleared another key's recipe", at);
    }
    check(at > 2, "the take was interrupted", at);
    return 0;
}
