/* X-S10 3.11: the film icon of the shooting display, still and movie, with an added film in use. The camera's own
 * film is PROVIA then, so stock draws PROVIA's icon; it becomes the added film's, the one its row has in the FILM
 * SIMULATION picker (36x36 as stock's). The film engine answers the film the live view is developed with: the
 * still choice, or in the movie position the movie one. The INFO display's icons are 60x30, with the film cartridge
 * in columns 10 to 52: the picker's icon is drawn into those. */
#include <target/fm_film_body.h>
#include "fm_stock_display_rec_icon.h"
#include "fm_film_xpp_choices.h"
#include "xpp_menu_stock.h"

enum { PROVIA = 0 };

extern const struct xpp_menu_stock_label film_labels[];

enum { INFO_LEFT = 9, INFO_WIDTH = 44 };

/* The live view's added film as its place in film_labels, or FILM_BODY_COUNT with none. */
static unsigned int live_film(void)
{
    FM_FilmId film;
    const int key = FM_FilmXp4_liveFilm(PROVIA, &film) ? FM_filmKeyForId(film) : -1;
    return key < (int)FILM_BODY_FIRST || key >= (int)(FILM_BODY_FIRST + FILM_BODY_COUNT) ? FILM_BODY_COUNT :
           (unsigned int)key - FILM_BODY_FIRST;
}

static void film_rec_icon(void *packet, const struct FM_StockDisplayChain *next)
{
    const uint32_t stock = FM_StockDisplay_recIcon(packet);
    const unsigned int film = stock == FILM_BODY_REC_ICON || stock == FILM_BODY_REC_INFO_ICON ? live_film() : FILM_BODY_COUNT;
    if (film == FILM_BODY_COUNT)
        FM_StockDisplay_next(packet, next);
    else if (stock == FILM_BODY_REC_ICON)
        FM_StockDisplay_nextIcon(packet, next, film_labels[film].icon);
    else
        FM_StockDisplay_nextIconWithin(packet, next, film_labels[film].icon, INFO_LEFT, INFO_WIDTH);
}
/* Before HUD LAYOUT moves the icon (230). */
FM_STOCK_DISPLAY_FILTER(150, film_rec_icon);
