/* CARD FILMS on the X100F 2.12 (x100f-212.h XPP_FILM_CARDS): the published card films, shared by film-sims-x100f
 * (cards.c: the records, rows, icons, selection), card-films (the parser and the X70 -> X100F conversion),
 * hide-films, recipes and lib/films/icon-packs. Card film k is stored film value XPP_FILM_CARD_FIRST_STORED + k and
 * menu key XPP_FILM_CARD_FIRST_KEY + k; slots are filled in file-ID order, so a film keeps its slot while the card
 * keeps its files. Nothing here writes stored state.
 */
#ifndef FILM_CARDS_XPP_H
#define FILM_CARDS_XPP_H
#include "film_xt20.h"

/* This body's added films (lib/films/xt20/films.generated.c). */
extern const struct xt20_film_recipe xt20_film_recipes[XT20_FILM_COUNT];

#define FILM_CARD_NAME_MAX 27           /* the X70's FILM_NAME_MAX */
#define FILM_CARD_FILE_MAX 12           /* NNNXXXXX.JSN */
#define FILM_CARD_DETAIL_MAX 70         /* three preview lines of 22 (the X70's FILM_DESCRIPTION_WIDTH) + breaks */

/* One card film as card-films hands it over: X100F-ready recipe, ALL CAPS name, preview lines ('\n' between),
 * its X70 file ID (200..215) and file name, and its icon (an X70 slug index of film_card_slugs, or -1 for the base's). */
struct film_card_film {
    struct xt20_film_recipe recipe;
    char file[FILM_CARD_FILE_MAX + 1];
    char name[FILM_CARD_NAME_MAX + 1];
    char detail[FILM_CARD_DETAIL_MAX + 1];
    unsigned short id;
    signed char icon;
};

/* The X70 slugs a file may name as `base` or `icon` (lib/films' X70 list, plus this body's ACROS), with the X100F
 * stored film value a base maps to and the FILM ICONS slug (lib/films/icon-packs order) its icon draws as. */
struct film_card_slug { const char *slug; unsigned char stored, icon; };
extern const struct film_card_slug film_card_slugs[];
extern const unsigned int film_card_slug_count;
int film_card_slug_index(const char *text, int length);  /* -1 unknown */

/* Publishing (card-films, on lib/settings' timer, one step per call): begin empties the table (processing leaves the
 * card films first), add fills the next slot (-1 full), done publishes: names, icons, and on the ui task the lists
 * (hide-films), the HIDE FILMS rows, recipes' film names and persist.c's restore by file name. */
void film_cards_begin(void);
int film_cards_add(const struct film_card_film *film);
void film_cards_done(void);

/* Readers. */
extern volatile unsigned int film_card_count;   /* loaded slots [0, count) */
extern volatile unsigned int film_cards_published;   /* publishes so far (0: not yet known) */
const struct xt20_film_recipe *film_card_select(unsigned int stored);
int film_card_slot_of_code(unsigned int stored);  /* slot of a loaded card film's stored value, or -1 */
int film_card_slot_of_key(unsigned int key);      /* slot of a card row key (loaded or not), or -1 */
int film_card_slot_by_name(const char *name);     /* loaded slot whose file name or film name is `name`, or -1 */
const char *film_card_file(unsigned int slot);    /* loaded slot's file name, or 0 */
const char *film_card_name(unsigned int slot);    /* loaded slot's ALL CAPS name, or 0 */
unsigned int film_card_id(unsigned int slot);     /* loaded slot's X70 file ID, or 0 */
/* lib/films/icon-packs: the FILM ICONS id a card row's icon slot id draws as (its film's slug), or 0. */
unsigned int film_card_icon_target(unsigned int id);
#endif
