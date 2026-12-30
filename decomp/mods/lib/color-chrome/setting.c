/* Resolve COLOR CHROME EFFECT / FX BLUE levels to a table configuration from
 * the decoded profiles (firmware_tables.py) and, for the sector law, the
 * fitted parameters (law.json). */
#include "x70_color_chrome_setting.h"
#include "x70_color_chrome_law.generated.h"

static const unsigned short profiles[X70_CHROME_BANKS][X70_CHROME_LEVELS][X70_CHROME_LEVELS][6] = X70_CHROME_PROFILES;
static const short planes[X70_CHROME_BANKS][2][2][6][2] = X70_CHROME_PLANES;
static const unsigned short bounds[6] = X70_CHROME_BOUNDS;
static const struct x70_chrome_law default_law = X70_CHROME_KAPPA;
static const struct x70_chrome_shape shapes[2] = X70_CHROME_SHAPES;

#if X70_CHROME_FAMILIES
static const struct x70_chrome_law family_laws[X70_CHROME_FAMILIES] = X70_CHROME_FAMILY_LAWS;
static const unsigned char family_films[X70_CHROME_FAMILY_FILM_COUNT][2] = X70_CHROME_FAMILY_FILMS;
#endif

unsigned int x70_chrome_film_family(unsigned int film)
{
#if X70_CHROME_FAMILIES
    unsigned int i;
    for (i = 0; i < X70_CHROME_FAMILY_FILM_COUNT; ++i)
        if (family_films[i][0] == film)
            return family_films[i][1] + 1u;
#endif
    (void)film;
    return 0;
}

const struct x70_chrome_law *x70_chrome_family_law(unsigned int family)
{
#if X70_CHROME_FAMILIES
    if (family && family <= X70_CHROME_FAMILIES)
        return &family_laws[family - 1];
#endif
    (void)family;
    return 0;
}

int x70_chrome_setting(unsigned int bank, const struct x70_chrome_law *law, unsigned int effect,
                       unsigned int blue, struct x70_chrome_config *out)
{
    unsigned int i, nodes = bank == X70_CHROME_REALA_ACE_WORKING || bank == X70_CHROME_ORDINARY_WORKING;
    if (bank >= X70_CHROME_BANKS || effect >= X70_CHROME_LEVELS || blue >= X70_CHROME_LEVELS)
        return -22;
    if ((bank == X70_CHROME_ORDINARY || bank == X70_CHROME_ORDINARY_WORKING) && !effect && !blue)
        return 0;
    if (!law)
        law = &default_law;
    for (i = 0; i < 6; ++i) {
        unsigned int row = profiles[bank][effect][blue][i];
        out->bounds[i] = bounds[i];
        out->family[i] = row & 1;
        out->scale[i] = row >> 1;
    }
    for (i = 0; i < 12; ++i)
        (&out->planes[0][0])[i] = (&planes[bank][effect != 0][blue != 0][0][0])[i];
    out->nodes = nodes;
    out->kappa[0] = nodes ? 0 : law->kappa[0];
    out->kappa[1] = nodes ? 0 : law->kappa[1];
    out->shapes[0] = shapes[0];
    out->shapes[1] = shapes[1];
    return 1;
}
