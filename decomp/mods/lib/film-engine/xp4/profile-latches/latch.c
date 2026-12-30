/* lib/films/xt4 latches: the recipe each build's slot computation answered, kept per key.
 *
 * Stock builds a film's image parameters into a profile, slot computation first (film_slot_for_stored), then the
 * stages that read the film's data (matrix, tone curves, chroma, luma bands), each passed the profile again. Live
 * view and the still at capture build different profiles in different tasks, on different cores (X-S10 3.11 in the
 * emulator: live view's static profile 0x2da7668 on cores 1 and 3, the still's 0x332b6a4 on core 0, both during the
 * capture). With one latch for all, a live build's slot computation on another core could replace the answer between
 * a still build's slot computation and its later stages. So processing.c keeps one entry per profile, and a stage
 * reads the entry of the profile it is given. chroma.c keeps one per task: the chroma base read has no profile, and
 * it runs inside its chroma build, in the build's task.
 *
 * Any task may take over any entry, on another core, at any point of a reader or a writer. So an entry's recipe is
 * written only by the task that holds the entry: latch_hold replaces its key by HELD in one compare-and-swap, which
 * fails when the key is no longer the one looked for, and latch_release writes the recipe and then the key. A key not
 * seen before takes a free entry, or the next one in turn when none is free. The key that held it then has no recipe
 * (its build takes stock data), never another key's.
 *
 * film_xt4_latch_get holds nothing. It reads the key, the recipe and the key again. A recipe another key's writer
 * stored was stored after that writer's HELD (the release store in latch_release: a dmb before the recipe's str), and
 * the get's second read of the key is made after its read of the recipe (the acquire load: a dmb after the recipe's
 * ldr). So a get that read another key's recipe finds HELD or that key, not its own, and answers none. Its own key
 * cannot have come back in between: only the key's own build writes it, and that build is the one reading. */
#include "include/film_xt4.h"

#define HELD ((const void *)-1)     /* neither a profile's address nor a task's id */

static int latch_hold(struct film_xt4_latch *latch, const void *key)
{
    return __atomic_compare_exchange_n(&latch->key, &key, HELD, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
}

static void latch_release(struct film_xt4_latch *latch, const void *key, const struct xt4_film_recipe *recipe)
{
    __atomic_store_n(&latch->recipe, recipe, __ATOMIC_RELEASE);
    __atomic_store_n(&latch->key, key, __ATOMIC_RELEASE);
}

/* The entry whose key was `key` (0: a free one), now held by the caller; 0 when there is none. */
static struct film_xt4_latch *latch_hold_key(struct film_xt4_latches *latches, const void *key)
{
    unsigned int i;

    for (i = 0; i < FILM_XT4_LATCHES; i++)
        if (latch_hold(&latches->entries[i], key))
            return &latches->entries[i];
    return 0;
}

void film_xt4_latch_set(struct film_xt4_latches *latches, const void *key, const struct xt4_film_recipe *recipe)
{
    struct film_xt4_latch *latch;
    unsigned int i;

    if (recipe && film_xt4_latch_get(latches, key) == recipe)
        return;         /* live view's builds: most answer what the last one did */
    latch = latch_hold_key(latches, key);
    if (!latch)
        latch = latch_hold_key(latches, 0);
    for (i = 0; !latch && i < FILM_XT4_LATCHES; i++) {
        struct film_xt4_latch *next =
            &latches->entries[__atomic_fetch_add(&latches->next, 1, __ATOMIC_RELAXED) & (FILM_XT4_LATCHES - 1)];
        const void *held_by = __atomic_load_n(&next->key, __ATOMIC_RELAXED);

        if (held_by != HELD && latch_hold(next, held_by))
            latch = next;
    }
    if (latch)          /* else every entry was being written at that moment: the build has no recipe */
        latch_release(latch, key, recipe);
}

const struct xt4_film_recipe *film_xt4_latch_get(struct film_xt4_latches *latches, const void *key)
{
    unsigned int i;

    for (i = 0; i < FILM_XT4_LATCHES; i++) {
        const struct film_xt4_latch *latch = &latches->entries[i];
        const struct xt4_film_recipe *recipe;

        if (__atomic_load_n(&latch->key, __ATOMIC_ACQUIRE) != key)
            continue;
        recipe = __atomic_load_n(&latch->recipe, __ATOMIC_ACQUIRE);
        return __atomic_load_n(&latch->key, __ATOMIC_RELAXED) == key ? recipe : 0;
    }
    return 0;
}

int film_xt4_latch_take(struct film_xt4_latches *latches, const void *key, const struct xt4_film_recipe **recipe)
{
    struct film_xt4_latch *latch = latch_hold_key(latches, key);

    *recipe = latch ? latch->recipe : 0;
    if (latch)
        latch_release(latch, key, 0);
    return latch != 0;
}
