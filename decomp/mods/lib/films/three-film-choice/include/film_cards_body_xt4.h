/* The X-T4 family's card-film conversion for lib/films/picker/xpp/cards.c (the X-S10 3.11 builds it): film_cards_channel31.h
 * on lib/films/xt4's recipe (film_xt4.h: XT4_KEEP_*; film_gen_xt4.h: xt4_card_bases). The slot computation has stock
 * compute the slot of the recipe's base (lib/film-engine/xp4/profile-latches gate.c), so the recipe takes both. */
#ifndef FILM_CARDS_BODY_H
#define FILM_CARDS_BODY_H
#include "film_sims.h"
#include "film_body_xt4.h"

#define CARD_BASE struct xt4_card_base
#define CARD_BASES xt4_card_bases
#define CARD_BASE_SHIFT XT4_CARD_BASE_SHIFT
#define CARD_SET_BASE(recipe, from) ((recipe)->base = (from)->base, (recipe)->slot = (from)->slot)
#define CARD_KEEP_MATRIX XT4_KEEP_MATRIX
#define CARD_KEEP_CHROMA XT4_KEEP_CHROMA
#define CARD_KEEP_CURVE XT4_KEEP_CURVE
#define CARD_KEEP_LUMA XT4_KEEP_LUMA
#define CARD_KNOTS XT4_TONE_KNOTS
#include "film_cards_channel31.h"

#endif
