/* WARM CHROME's REC film slot. PROVIA backs the choice, so the film status
 * block draws W/C under the same native visibility gates as the stock films. */
#include "film_body_xt20.h"
#include "film_xt20_icons.h"
#include "fm_film_provider.h"

extern unsigned int osd_element_shown(unsigned int element);
extern int osd_film_slot_hidden(void);
extern unsigned long long osd_setp_get64(unsigned int property);

enum { FILM_ELEMENT = 0xb, STOCK_PROVIA = 0, WARM_CHROME_FILM = 24 };

unsigned int FM_Xt20_recFilmIcon(void)
{
    FM_FilmId film;
    const FM_FilmDevelopment live = {.purpose = FM_FILM_LIVE_VIEW, .stored = STOCK_PROVIA};
    if (FM_FilmEngine_ask(&live, &film, 0) == FM_FILM_ADDED && film == WARM_CHROME_FILM && osd_setp_get64(FILM_BODY_PROPERTY) == STOCK_PROVIA &&
        (osd_element_shown(FILM_ELEMENT) & 0xff) == 1 && !osd_film_slot_hidden())
        return XPP_ICON_WORD(film_xt20_leica_x_picker_icon);
    return 0;
}
