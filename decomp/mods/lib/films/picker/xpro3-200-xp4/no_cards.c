/* Card films on the X-Pro3 2.00: not ported, as on the X-E4 (#2094's lib/films/xe4-choice/no_cards.c). film_user_publish
 * publishes none, and the card rows of the FILM SIMULATION choice stay hidden (film_card_count and film_card_shown
 * stay 0). The rows' label texts exist because film_labels_xpro3.generated.h points at them. */
#include "x70mod.h"
#include "x70_menu.h"
#include "xpp_menu_stock.h"
#include "film_body_xpro3.h"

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

