#include "fm_film_rows.h"

#include <assert.h>
#include <stdio.h>

#define BIT(key) (UINT32_C(1) << (key))

static const unsigned int main_rows[] = {0, 3, 1, 14, 17, 13, 12, 15, 16, 18, 19, 20, 7, 5};
static const unsigned int flat_rows[] = {0, 3, 1, 14, 17, 13, 12, 15, 16, 18, 19, 21, 23, 22, 24, 8, 10, 9, 11, 5};
static const unsigned int acros_rows[] = {21, 23, 22, 24};
static const unsigned int mono_rows[] = {8, 10, 9, 11};
#define COUNT(rows) (sizeof rows / sizeof rows[0])

static unsigned int status(uint32_t hidden, uint32_t protected, enum FM_FilmRowScope scope,
                           unsigned int key, unsigned int stock)
{
    struct FM_FilmRows rows = {hidden, protected, true};
    return FM_FilmRowStatus(&rows, scope, key, stock);
}

static void hidden_and_protected(void)
{
    uint32_t hidden = BIT(14) | BIT(15);
    assert(status(hidden, 0, FM_FILM_ROW_SCOPE_MAIN, 14, 0) == 3);
    assert(status(hidden, 0, FM_FILM_ROW_SCOPE_MAIN, 14, 1) == 3);
    assert(status(hidden, 0, FM_FILM_ROW_SCOPE_MAIN, 0, 0) == 0);
    /* The effective film and an FS slot film stay in the list. */
    assert(status(hidden, BIT(15), FM_FILM_ROW_SCOPE_MAIN, 15, 0) == 0);
    assert(status(hidden, BIT(15), FM_FILM_ROW_SCOPE_MAIN, 14, 0) == 3);
    assert(status(hidden, BIT(14) | BIT(15), FM_FILM_ROW_SCOPE_MAIN, 14, 0) == 0);
}

static void passthrough(void)
{
    uint32_t hidden = BIT(14) | BIT(20);
    /* Stock's own gray and hidden answers stand. */
    assert(status(hidden, 0, FM_FILM_ROW_SCOPE_MAIN, 14, 2) == 2);
    assert(status(hidden, 0, FM_FILM_ROW_SCOPE_MAIN, 14, 3) == 3);
    assert(status(hidden, 0, FM_FILM_ROW_SCOPE_MAIN, 0, 2) == 2);
    /* The whole-setting query and keys that are no film. */
    assert(status(hidden, 0, FM_FILM_ROW_SCOPE_MAIN, FM_FILM_WHOLE_SETTING_KEY, 0) == 0);
    assert(status(hidden, 0, FM_FILM_ROW_SCOPE_MAIN, 2, 0) == 0);
    assert(status(hidden, 0, FM_FILM_ROW_SCOPE_MAIN, 4, 0) == 0);
    assert(status(hidden, 0, FM_FILM_ROW_SCOPE_MAIN, 0x7fffffff, 0) == 0);
    /* An empty mask and an unresolved sample change nothing. */
    assert(status(0, BIT(14), FM_FILM_ROW_SCOPE_MAIN, 14, 0) == 0);
    struct FM_FilmRows unresolved = {hidden, 0, false};
    assert(FM_FilmRowStatus(&unresolved, FM_FILM_ROW_SCOPE_MAIN, 14, 0) == 0);
    assert(FM_FilmRowStatus(&unresolved, FM_FILM_ROW_SCOPE_MAIN, 20, 0) == 0);
}

static void families(void)
{
    /* A hidden family hides its parent and its four variants. */
    uint32_t hidden = BIT(20) | BIT(7);
    assert(status(hidden, 0, FM_FILM_ROW_SCOPE_MAIN, 20, 0) == 3);
    assert(status(hidden, 0, FM_FILM_ROW_SCOPE_MAIN, 7, 0) == 3);
    for (size_t i = 0; i < COUNT(acros_rows); ++i)
        assert(status(hidden, 0, FM_FILM_ROW_SCOPE_MAIN, acros_rows[i], 0) == 3);
    for (size_t i = 0; i < COUNT(mono_rows); ++i)
        assert(status(hidden, 0, FM_FILM_ROW_SCOPE_MAIN, mono_rows[i], 0) == 3);
    /* One protected variant keeps its parent and itself, and only itself. */
    uint32_t keep = BIT(22);
    assert(status(hidden, keep, FM_FILM_ROW_SCOPE_MAIN, 20, 0) == 0);
    assert(status(hidden, keep, FM_FILM_ROW_SCOPE_MAIN, 22, 0) == 0);
    assert(status(hidden, keep, FM_FILM_ROW_SCOPE_MAIN, 21, 0) == 3);
    assert(status(hidden, keep, FM_FILM_ROW_SCOPE_MAIN, 23, 0) == 3);
    assert(status(hidden, keep, FM_FILM_ROW_SCOPE_MAIN, 24, 0) == 3);
    assert(status(hidden, keep, FM_FILM_ROW_SCOPE_MAIN, 7, 0) == 3);
    assert(status(hidden, keep, FM_FILM_ROW_SCOPE_ACROS, 22, 0) == 0);
    assert(status(hidden, keep, FM_FILM_ROW_SCOPE_ACROS, 21, 0) == 3);
    /* A protected parent key stays too. */
    assert(status(hidden, BIT(20), FM_FILM_ROW_SCOPE_MAIN, 20, 0) == 0);
    /* A single hidden variant leaves the family and its other variants. */
    assert(status(BIT(21), 0, FM_FILM_ROW_SCOPE_MAIN, 20, 0) == 0);
    assert(status(BIT(21), 0, FM_FILM_ROW_SCOPE_MAIN, 21, 0) == 3);
    assert(status(BIT(21), 0, FM_FILM_ROW_SCOPE_MAIN, 23, 0) == 0);
    /* Every variant hidden one by one hides the parent. */
    assert(status(BIT(21) | BIT(22) | BIT(23) | BIT(24), 0, FM_FILM_ROW_SCOPE_MAIN, 20, 0) == 3);
    /* A sublist of only hidden variants has nothing to keep: it passes through. */
    assert(status(hidden, 0, FM_FILM_ROW_SCOPE_ACROS, 21, 0) == 0);
    assert(status(hidden, 0, FM_FILM_ROW_SCOPE_MONOCHROME, 8, 0) == 0);
    /* The main list of a hidden ACROS but visible rest keeps standalone films. */
    assert(status(BIT(20), 0, FM_FILM_ROW_SCOPE_MAIN, 0, 0) == 0);
}

static unsigned int rows_not_hidden(uint32_t hidden, uint32_t protected, enum FM_FilmRowScope scope,
                                    const unsigned int *keys, size_t count)
{
    unsigned int shown = 0;
    for (size_t i = 0; i < count; ++i)
        shown += status(hidden, protected, scope, keys[i], 0) != 3;
    return shown;
}

/* Hide everything and protect little: a list keeps rows and protected films. */
static void never_empty(void)
{
    uint32_t every = BIT(25) - 1;
    assert(rows_not_hidden(every, BIT(15), FM_FILM_ROW_SCOPE_MAIN, main_rows, COUNT(main_rows)) == 1);
    assert(status(every, BIT(15), FM_FILM_ROW_SCOPE_MAIN, 15, 0) == 0);
    /* No protected film at all: stock's list stays whole. */
    assert(rows_not_hidden(every, 0, FM_FILM_ROW_SCOPE_MAIN, main_rows, COUNT(main_rows)) == COUNT(main_rows));
    assert(rows_not_hidden(every, 0, FM_FILM_ROW_SCOPE_MAIN, flat_rows, COUNT(flat_rows)) == COUNT(flat_rows));

    uint32_t seed = 12345;
    for (int round = 0; round < 20000; ++round) {
        seed = seed * 1664525u + 1013904223u;
        uint32_t hidden = (seed >> 3) & (BIT(25) - 1);
        seed = seed * 1664525u + 1013904223u;
        uint32_t protected = (seed >> 5) & (BIT(25) - 1) & (seed >> 11) & (seed >> 17);
        for (int scope = 0; scope < 3; ++scope) {
            const unsigned int *keys[2] = {scope == 0 ? main_rows : scope == 1 ? acros_rows : mono_rows,
                                           scope == 0 ? flat_rows : NULL};
            size_t counts[2] = {scope == 0 ? COUNT(main_rows) : 4, scope == 0 ? COUNT(flat_rows) : 0};
            for (int shape = 0; shape < (scope == 0 ? 2 : 1); ++shape) {
                assert(rows_not_hidden(hidden, protected, (enum FM_FilmRowScope)scope, keys[shape],
                                       counts[shape]) >= 1);
                for (size_t i = 0; i < counts[shape]; ++i) {
                    unsigned int key = keys[shape][i];
                    unsigned int result = status(hidden, protected, (enum FM_FilmRowScope)scope, key, 0);
                    /* A protected film is never hidden, nor the parent of one. */
                    if (protected & BIT(key))
                        assert(result != 3);
                    if (scope == 0 && key == 20 && (protected & (BIT(21) | BIT(22) | BIT(23) | BIT(24))))
                        assert(result != 3);
                    if (scope == 0 && key == 7 && (protected & (BIT(8) | BIT(9) | BIT(10) | BIT(11))))
                        assert(result != 3);
                    /* The hook never lowers a status stock gave. */
                    assert(status(hidden, protected, (enum FM_FilmRowScope)scope, key, 2) == 2);
                    assert(status(hidden, protected, (enum FM_FilmRowScope)scope, key, 3) == 3);
                }
            }
        }
    }
}

int main(void)
{
    hidden_and_protected();
    passthrough();
    families();
    never_empty();
    puts("xp5_film_rows_pure ok");
    return 0;
}
