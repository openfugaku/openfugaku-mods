#include "fm_film_rows.h"

#define BIT(key) (UINT32_C(1) << (key))
#define ACROS_VARIANTS (BIT(21) | BIT(22) | BIT(23) | BIT(24))
#define MONOCHROME_VARIANTS (BIT(8) | BIT(9) | BIT(10) | BIT(11))
#define STANDALONE (BIT(0) | BIT(1) | BIT(3) | BIT(5) | BIT(12) | BIT(13) | BIT(14) | BIT(15) | \
                    BIT(16) | BIT(17) | BIT(18) | BIT(19))

static uint32_t variants_of(unsigned int parent)
{
    return parent == 20 ? ACROS_VARIANTS : MONOCHROME_VARIANTS;
}

static uint32_t family_key(unsigned int leaf)
{
    if (BIT(leaf) & ACROS_VARIANTS)
        return BIT(20);
    return (BIT(leaf) & MONOCHROME_VARIANTS) ? BIT(7) : BIT(leaf);
}

static uint32_t leaves_of(enum FM_FilmRowScope scope)
{
    return scope == FM_FILM_ROW_SCOPE_ACROS ? ACROS_VARIANTS :
        scope == FM_FILM_ROW_SCOPE_MONOCHROME ? MONOCHROME_VARIANTS :
        STANDALONE | ACROS_VARIANTS | MONOCHROME_VARIANTS;
}

/* The variants and standalone films of the scope that stay offered. */
static uint32_t offered(const struct FM_FilmRows *rows, enum FM_FilmRowScope scope)
{
    uint32_t leaves = leaves_of(scope);
    uint32_t shown = 0;
    for (unsigned int key = 0; key < 25; ++key) {
        if (!(leaves & BIT(key)))
            continue;
        bool hidden = (rows->hidden & (BIT(key) | family_key(key))) != 0;
        if (!hidden || (rows->protected & BIT(key)))
            shown |= BIT(key);
    }
    return shown;
}

unsigned int FM_FilmRowStatus(const struct FM_FilmRows *rows, enum FM_FilmRowScope scope,
                              unsigned int key, unsigned int stock)
{
    if (stock >= 2 || !rows->resolved || !rows->hidden || key >= 25)
        return stock;
    bool parent = scope == FM_FILM_ROW_SCOPE_MAIN && (key == 20 || key == 7);
    uint32_t shown = offered(rows, scope);
    if (!shown)
        return stock;
    if (parent) {
        if ((rows->protected & BIT(key)) || (shown & variants_of(key)))
            return stock;
        return FM_FILM_ROW_HIDDEN;
    }
    if (!(BIT(key) & leaves_of(scope)))
        return stock;
    return (shown & BIT(key)) ? stock : FM_FILM_ROW_HIDDEN;
}
