/* Host check of lib/films/xt4 latch.c: each key reads back its own last answer. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

#include "film_xt4.h"

const struct xt4_film_recipe xt4_film_recipes[XT4_FILM_COUNT];

static struct film_xt4_latches latches;
static unsigned char profiles[10][0x200];
#define LIVE (profiles[0])
#define STILL (profiles[1])
#define R(n) (&xt4_film_recipes[n])
#define SET(key, recipe) film_xt4_latch_set(&latches, (key), (recipe))
#define GET(key) film_xt4_latch_get(&latches, (key))
enum { ROUNDS = 200000 };

static void check(int ok, const char *what)
{
    if (!ok) {
        fprintf(stderr, "latch: %s\n", what);
        exit(1);
    }
}

/* A still build's slot computation, then a live build's on another core, then the still's later stages. */
static void interleaved_live_build(void)
{
    check(!GET(STILL), "a key with no entry has no recipe");
    SET(LIVE, R(1));
    SET(STILL, R(0));
    SET(LIVE, 0);
    check(GET(STILL) == R(0), "the still keeps its own answer across a live build");
    check(!GET(LIVE), "the live build reads its own answer");
    SET(STILL, 0);
    SET(LIVE, R(2));
    check(!GET(STILL), "a cleared latch stays cleared across a live build");
    check(GET(LIVE) == R(2), "the live build's answer");
}

/* Past eight keys, an entry is reused: the key that held it reads no recipe, never another's. */
static void full_table(void)
{
    unsigned int n, lost = 0;

    for (n = 2; n < 8; n++)
        SET(profiles[n], R(n % 3));
    for (n = 0; n < 8; n++)
        check(GET(profiles[n]) == (n == 0 ? R(2) : n == 1 ? 0 : R(n % 3)), "eight keys kept");
    SET(profiles[8], R(1));
    SET(profiles[9], R(2));
    check(GET(profiles[8]) == R(1) && GET(profiles[9]) == R(2), "new keys kept");
    for (n = 0; n < 8; n++) {
        const struct xt4_film_recipe *recipe = GET(profiles[n]);

        if (!recipe && n != 1)
            lost++;
        else
            check(recipe == (n == 0 ? R(2) : n == 1 ? 0 : R(n % 3)), "a reused entry answers no other key");
    }
    check(lost <= 2, "two new keys reuse at most two entries");
}

/* Chroma builds: each task's base read takes the answer its own build latched, once. */
static void tasks(void)
{
    static struct film_xt4_latches builds;
    const void *still = (const void *)7, *live = (const void *)9;
    const struct xt4_film_recipe *recipe = R(2);

    check(!film_xt4_latch_take(&builds, still, &recipe) && !recipe, "a task with no entry is unmatched");
    film_xt4_latch_set(&builds, still, R(0));
    film_xt4_latch_set(&builds, live, R(1));
    check(film_xt4_latch_take(&builds, still, &recipe) && recipe == R(0), "the still's build");
    check(film_xt4_latch_take(&builds, still, &recipe) && !recipe, "taken once");
    film_xt4_latch_set(&builds, live, 0);
    check(film_xt4_latch_take(&builds, live, &recipe) && !recipe, "a build that latched no recipe");
}

/* Two cores, each running chroma builds in its own task: a build's base read always takes its own build's answer,
 * whatever the other task latched in between. */
static struct film_xt4_latches racing_builds;

static void *race_builds(void *argument)
{
    unsigned int core = (unsigned int)(size_t)argument, i;
    const void *task = (const void *)(size_t)(core + 1);

    for (i = 0; i < ROUNDS; i++) {
        const struct xt4_film_recipe *mine = (i + core) % 4 == 3 ? 0 : R((i + core) % 4), *read = R(0);

        film_xt4_latch_set(&racing_builds, task, mine);
        if (!film_xt4_latch_take(&racing_builds, task, &read) || read != mine) {
            fprintf(stderr, "latch: build on core %u round %u read another answer\n", core, i);
            exit(1);
        }
    }
    return 0;
}

/* Two cores: one key's answers never show through another's. */
static unsigned char racing[2][0x200];

static void *race(void *argument)
{
    unsigned int core = (unsigned int)(size_t)argument, i;

    for (i = 0; i < ROUNDS; i++) {
        const struct xt4_film_recipe *mine = R((i + core) % 3);

        SET(racing[core], mine);
        if (GET(racing[core]) != mine) {
            fprintf(stderr, "latch: core %u round %u read another answer\n", core, i);
            exit(1);
        }
    }
    return 0;
}

int main(void)
{
    pthread_t threads[2];
    unsigned int n;

    interleaved_live_build();
    full_table();
    tasks();
    for (n = 0; n < FILM_XT4_LATCHES; n++)
        latches.entries[n].key = 0;
    for (n = 0; n < 2; n++)
        check(!pthread_create(&threads[n], 0, race, (void *)(size_t)n), "thread");
    for (n = 0; n < 2; n++)
        pthread_join(threads[n], 0);
    for (n = 0; n < 2; n++)
        check(!pthread_create(&threads[n], 0, race_builds, (void *)(size_t)n), "thread");
    for (n = 0; n < 2; n++)
        pthread_join(threads[n], 0);
    return 0;
}
