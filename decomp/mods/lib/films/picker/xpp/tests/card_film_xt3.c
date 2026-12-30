/* A channel31 body's card-film conversion (../../include/film_cards_channel31.h) on the host, for card_film_xt3.py:
 * the X-T3's, or the X-T4 family's by its include directories. */
#include <string.h>
#include <target/fm_film_cards_body.h>

volatile unsigned int film_card_refits;

enum { MATRIX, CHROMA, BOUNDS, SHIFT, GAIN, WIDTHS, POINTS };
static const unsigned char authored[] = {
    FILM_AUTHORED_MATRIX, FILM_AUTHORED_CHROMA, FILM_AUTHORED_LUMA, FILM_AUTHORED_LUMA, FILM_AUTHORED_LUMA,
    0, FILM_AUTHORED_CURVE };

static struct film_user film;

unsigned int card_film_recipe_size(void)
{
    return sizeof(film_body_recipe);
}

/* Starts a film as lib/film-storage's parser does, from the base's film_sources entry. */
int card_film_begin(const char *base)
{
    memset(&film, 0, sizeof film);
    while (film.base < FILM_SOURCE_COUNT && strcmp(film_icon_names[film.base].name, base)) ++film.base;
    if (film.base == FILM_SOURCE_COUNT) return -1;
    film.recipe = film_sources[film.base];
    return 0;
}

/* One value of a group the file gives. */
void card_film_give(unsigned int group, unsigned int index, int value)
{
    struct film_recipe *r = &film.recipe;

    film.authored_groups |= authored[group];
    switch (group) {
    case MATRIX: r->matrix[index] = (short)value; break;
    case CHROMA: r->chroma[index] = (short)value; break;
    case BOUNDS: r->bounds[index] = (unsigned char)value; break;
    case SHIFT: r->corrections[index] = (short)value; break;
    case GAIN: r->gains[index] = (unsigned short)value; break;
    case WIDTHS: r->segments[index] = (unsigned char)value; break;
    case POINTS: r->points[index] = (unsigned short)value; break;
    }
}

void card_film_convert(film_body_recipe *out)
{
    FILM_BODY_CONVERT_FILM(&film, out);
}
