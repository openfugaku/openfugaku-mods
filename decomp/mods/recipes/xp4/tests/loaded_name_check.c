/* Host check of RecipesXp4_nameOfSettings (fields.c) against applies on another core: two recipes are applied in turn
 * while another thread asks whose the settings each of them leaves are. The answer is that recipe's whole name or
 * none, or that the settings are not the named recipe's any more. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../fields.c"

enum { ROUNDS = 200000, STOCK_COLOR = P_COLOR };
static const unsigned int colors[] = {0, 0, 0, 40, 1, 0, 0, 0, 0xffff, 0xffff, 0xffff, 0xffff};
static RecipesXp4_Recipe recipes[2], left[2];
static int done;

static void apply(unsigned int n)
{
    host_call_count = 0;
    RecipesXp4_hostSetEffectiveKey(STOCK_COLOR, n);
    (void)RecipesXp4_apply(&recipes[n]);
}

static void *ask(void *unused)
{
    unsigned int n = 0, i, named = 0;
    int edited;
    char name[RECIPES_XP4_NAME_MAX + 1];

    (void)unused;
    while (!__atomic_load_n(&done, __ATOMIC_ACQUIRE)) {
        n ^= 1;
        if (!RecipesXp4_nameOfSettings(&left[n], name, &edited) || edited) continue;
        for (i = 0; i < RECIPES_XP4_NAME_MAX; ++i)
            if (name[i] != recipes[n].name[i]) {
                fprintf(stderr, "the settings of %.31s were called %.31s\n", recipes[n].name, name);
                exit(1);
            }
        ++named;
    }
    return named ? &done : 0;
}

int main(void)
{
    pthread_t thread;
    void *named;
    unsigned int n;
    volatile int pause;

    RecipesXp4_hostReset();
    RecipesXp4_hostSetTable(STOCK_COLOR, colors);
    for (n = 0; n < 2; ++n) {
        memset(recipes[n].name, 'A' + (int)n, RECIPES_XP4_NAME_MAX);
        recipes[n].color = n ? 0 : 4;
        recipes[n].present = RecipesXp4_COLOR;
        apply(n);
        (void)RecipesXp4_readCurrent(&left[n]);
    }
    if (pthread_create(&thread, 0, ask, 0)) return 1;
    for (n = 0; n < ROUNDS; ++n) {
        apply(n & 1);
        for (pause = 0; pause < 400; ++pause) {}        /* time to be asked in */
    }
    __atomic_store_n(&done, 1, __ATOMIC_RELEASE);
    pthread_join(thread, &named);
    if (!named) fprintf(stderr, "no settings were ever named\n");
    return !named;
}
