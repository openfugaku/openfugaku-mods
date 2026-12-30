/* No SD card film storage on this body: the loader is not part of the build, so film_user_publish is never called with
 * films. No SD card film's rows are published or shown; the rows' text slots still exist because the generated labels
 * point at them. */
#include "x70mod.h"
#include "x70_menu.h"
#include "xpp_menu_stock.h"
#include "fm_film_body.h"

X70_SHARED film_body_recipe film_card_recipes[FILM_BODY_CARDS];
X70_SHARED volatile unsigned int film_card_count;
X70_SHARED volatile unsigned int film_card_shown, film_card_wanted;

static char no_text[1];
__attribute__((used, aligned(4))) struct xpp_menu_text film_card_names[FILM_BODY_CARDS] = {
    [0 ... FILM_BODY_CARDS - 1] = { XPP_MENU_TEXT_MAGIC, no_text } };
__attribute__((used, aligned(4))) struct xpp_menu_text film_card_details[FILM_BODY_CARDS] = {
    [0 ... FILM_BODY_CARDS - 1] = { XPP_MENU_TEXT_MAGIC, no_text } };

void film_user_publish(void)
{
}

const char *FM_filmCardName(unsigned int id)
{
    (void)id;
    return 0;
}

const char *FM_filmCardFile(unsigned int id)
{
    (void)id;
    return 0;
}
