/* Built-in film icons: GVFF bytes from shared geometry (film_icon_geometry.h). */
#include "fm_event.h"
#include "film_icon_geometry.h"
#include <string.h>

/* IEEE single bits of half / 2: every coordinate is on the half-unit grid. */
static unsigned int half_unit(unsigned int half)
{
    unsigned int exponent;
    if (!half)
        return 0;
    exponent = 31u - (unsigned int)__builtin_clz(half);
    return (126u + exponent) << 23 | ((half << (23u - exponent)) & 0x7fffffu);
}

static unsigned char *put(unsigned char *out, const void *data, unsigned int bytes)
{
    memcpy(out, data, bytes);
    return out + bytes;
}

void film_icon_build(const struct film_icon_group *group)
{
    unsigned int icon, path, ring, point;
    for (icon = 0; icon < group->count; icon++) {
        const struct film_icon_plan *plan = &group->plans[icon];
        const unsigned char *list = group->lists + plan->list;
        unsigned char *out = plan->blob;
        out = put(out, film_icon_headers[plan->style], sizeof film_icon_headers[0]);
        out = put(out, film_icon_paints, sizeof film_icon_paints);
        for (path = 0; path < FILM_ICON_PATHS; path++) {
            unsigned int rings = path ? plan->ink : plan->plate, points = 0, counts[2];
            for (ring = 0; ring < rings; ring++)
                points += group->points[group->rings[list[ring]]];
            counts[0] = points + rings;
            counts[1] = points * 8;
            out = put(out, film_icon_path_words[path], sizeof film_icon_path_words[0]);
            out = put(out, counts, sizeof counts);
            for (ring = 0; ring < rings; ring++) {
                unsigned int n = group->points[group->rings[list[ring]]];
                *out++ = 2;
                memset(out, 4, n - 1);
                out += n - 1;
                *out++ = 0;
            }
            memset(out, 0, 4 - counts[0] % 4);
            out += 4 - counts[0] % 4;
            for (ring = 0; ring < rings; ring++) {
                const unsigned char *at = group->points + group->rings[list[ring]];
                for (point = 0; point < 2u * at[0]; point++) {
                    unsigned int word = half_unit(at[1 + point]);
                    out = put(out, &word, 4);
                }
            }
            list += rings;
        }
    }
}

static void build_catalog_icons(void)
{
    film_icon_build(&film_icon_group_catalog);
}
FM_ON(FM_BootSettings, build_catalog_icons);
