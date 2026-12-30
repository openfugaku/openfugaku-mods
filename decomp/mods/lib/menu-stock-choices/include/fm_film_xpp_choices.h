#ifndef FILM_XPP_CHOICES_H
#define FILM_XPP_CHOICES_H

#include <target/fm_film_body.h>
#include "xpp_menu_stock.h"

enum {
    FILM_CHOICE_CARD_FIRST = FILM_BODY_FIRST + FILM_BODY_COUNT,
    FILM_CHOICE_COUNT = FILM_BODY_COUNT + FILM_BODY_CARDS
};

extern const unsigned int film_choice_likes[FILM_CHOICE_COUNT];
extern const char *const film_choice_names[FILM_CHOICE_COUNT];
extern const struct xpp_menu_stock_label film_labels[FILM_CHOICE_COUNT];
extern volatile unsigned int film_card_count, film_card_shown;
extern unsigned char film_card_ids[FILM_BODY_CARDS];

int FM_filmCardIdForKey(unsigned int key);
int FM_filmCardKeyForId(unsigned int id);
const char *FM_filmCardName(unsigned int id);
const char *FM_filmCardFile(unsigned int id);
int FM_filmIdForKey(unsigned int key);
int FM_filmKeyForId(unsigned int id);
/* Built-in choices use the native menu key. SD card films use their file
 * ID, so a change in catalog order cannot change the remembered film. */
unsigned int FM_filmChoiceIdentity(unsigned int key);
unsigned int FM_filmChoiceKey(unsigned int identity);
unsigned int FM_filmPublishedKey(unsigned int key);
const char *FM_filmEncodeChoice(unsigned int key);
unsigned int FM_filmDecodeChoice(const char *name);
const film_body_recipe *FM_filmRecipeForKey(unsigned int key);
#ifdef XPP_FILM_CARD_SNAPSHOTS
int FM_filmCardSnapshot(unsigned int id, film_body_recipe *recipe);
void FM_filmCardCatalogChanged(void);
#endif
int FM_filmShowChoices(unsigned int count);

#endif
