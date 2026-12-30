/* X-S10 3.11: the film icon of the shooting display with an added film: PROVIA's icon becomes the icon of the film
 * the live view is developed with; with a stock film, and for every other icon, stock's own part is drawn. */
#include "../xs10-311/rec_icon.c"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #condition); exit(1); } } while (0)

enum { VELVIA_ICON = 0xff0003be, FILM_ICON = 0xff000f00 };

const struct xpp_menu_stock_label film_labels[XT4_FILM_COUNT + XT4_FILM_CARDS] = {
    {.icon = FILM_ICON}, {.icon = FILM_ICON + 1}, {.icon = FILM_ICON + 2}, {.icon = FILM_ICON + 3}};

enum { NONE = -1, WITHOUT_ARTWORK = 100, FIRST_ID = 17 };
static int selected;
static uint32_t part_icon, drawn_icon;
static unsigned int asked, drawn_width;
static int drawn_left;

bool FM_FilmXp4_liveFilm(unsigned int stored, FM_FilmId *film)
{
    CHECK(stored == PROVIA);
    ++asked;
    *film = (FM_FilmId)selected + FIRST_ID;
    return selected != NONE;
}
int FM_filmKeyForId(unsigned int id) { return (int)(id - FIRST_ID + FILM_BODY_FIRST); }
uint32_t FM_StockDisplay_recIcon(const void *packet) { (void)packet; return part_icon; }
void FM_StockDisplay_next(void *packet, const struct FM_StockDisplayChain *next)
{ (void)packet; (void)next; drawn_icon = part_icon; }
void FM_StockDisplay_nextIcon(const void *packet, const struct FM_StockDisplayChain *next, uint32_t icon)
{ (void)packet; (void)next; drawn_icon = icon; }
void FM_StockDisplay_nextIconWithin(const void *packet, const struct FM_StockDisplayChain *next, uint32_t icon,
                                    int left, unsigned int width)
{ (void)packet; (void)next; drawn_icon = icon; drawn_left = left; drawn_width = width; }

static uint32_t drawn(uint32_t icon, int film)
{
    part_icon = icon;
    selected = film;
    drawn_left = 0;
    drawn_width = 0;
    film_rec_icon(0, 0);
    return drawn_icon;
}

int main(void)
{
    int film;
    for (film = 0; film < (int)XT4_FILM_COUNT; ++film) {
        CHECK(drawn(FILM_BODY_REC_ICON, film) == FILM_ICON + (unsigned int)film && !drawn_width);
        CHECK(drawn(FILM_BODY_REC_INFO_ICON, film) == FILM_ICON + (unsigned int)film);
        CHECK(drawn_left > 0 && drawn_left + drawn_width <= 60);        /* inside the display's 60x30 box */
    }
    CHECK(drawn(FILM_BODY_REC_INFO_ICON, NONE) == FILM_BODY_REC_INFO_ICON);
    CHECK(drawn(FILM_BODY_REC_ICON, NONE) == FILM_BODY_REC_ICON);
    CHECK(drawn(FILM_BODY_REC_ICON, WITHOUT_ARTWORK) == FILM_BODY_REC_ICON);     /* no artwork of its own */
    asked = 0;
    CHECK(drawn(VELVIA_ICON, 0) == VELVIA_ICON && !asked);
    CHECK(drawn(0, 0) == 0 && !asked);
    return 0;
}
