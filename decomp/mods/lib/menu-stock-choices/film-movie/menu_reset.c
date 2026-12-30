/* MOVIE MENU RESET takes an added movie film back too (the still menu's:
 * lib/menu-stock-choices/xpp/menu_reset.c). */
#include "fm_menu_stock_events.h"
#include "xpp_menu_stock.h"
#include "film_movie_body.h"

static void movie_film_menu_reset(const struct FM_StockMenuReset *reset)
{
    if (reset->menu == FM_STOCK_MENU_MOVIE) xpp_menu_stock_reset(FILM_MOVIE_PROPERTY);
}
FM_ON(FM_StockMenuReset, movie_film_menu_reset);
