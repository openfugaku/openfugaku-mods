/* The X-T3 5.11's card-film conversion for lib/films/picker/xpp/cards.c: film_cards_channel31.h on this body's recipe
 * (film_xt3.h: XT3_KEEP_*; film_gen_xt3.h: xt3_card_bases). */
#ifndef FILM_CARDS_BODY_H
#define FILM_CARDS_BODY_H
#include "film_sims.h"
#include "film_body_xt3.h"

#define CARD_BASE struct xt3_card_base
#define CARD_BASES xt3_card_bases
#define CARD_BASE_SHIFT XT3_CARD_BASE_SHIFT
#define CARD_SET_BASE(recipe, from) ((recipe)->slot = (from)->slot)
#define CARD_KEEP_MATRIX XT3_KEEP_MATRIX
#define CARD_KEEP_CHROMA XT3_KEEP_CHROMA
#define CARD_KEEP_CURVE XT3_KEEP_CURVE
#define CARD_KEEP_LUMA XT3_KEEP_LUMA
#define CARD_KNOTS XT3_TONE_KNOTS
#include "film_cards_channel31.h"

#endif
