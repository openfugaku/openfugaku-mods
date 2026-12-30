/* lib/films/picker/xpro3-200-xp4 REC film icon (#2094's lib/films/xe4): the shooting screen draws the film's 36x36 icon by stock icon id, 0xff0003a9
 * for PROVIA (emulator, X-E4 2.01: the REC and information screens draw it through icon_data, caller 0x3da16c4;
 * the stock film stays PROVIA under an added film, so stock draws PROVIA's STD). While an added film is the
 * FILM SIMULATION choice, icon 0x3a9's record in icon_table (0x1e896c, 12-byte records) points at the film's
 * own 36x36 artwork (lib/films/xt3-icons/xpro3-200-xp4 here, the picker icon, same size and kind), and the information screen's
 * FILM tile 0xff00070a (60x30) at the film's info tile; otherwise both point at
 * stock's data again. The same id is word 6 of PROVIA's I.Q. and Fn rows, the lists' second 36x36 icon, which
 * then shows the film too: the current film. Only the data pointer changes, on the live-view sync
 * (refresh.c), when the key changes. No timer and no state outside this file.
 * A card film row (LUT film, lut_cards.c) does the same with its C<n> icon and info tile, also on a build without the
 * added films' artwork (XP4_FILMS_NO_ART: only the added films' part is left out). */
#include "x70mod.h"
#include "fm_film_xp4.h"
#include "xpp_icons.h"
#include "film_xe4.h"
#include "fm_film_body.h"          /* lib/films (xpp/choice.c: film_choice_key, film_select_recipe) and the X-Pro3 binding */
#include "film_xe4_icons.h"

#ifdef XP4_FILM_REC_ICON
enum { REC_ICON = XP4_FILM_REC_ICON, INFO_ICON = XP4_FILM_INFO_ICON, FIRST = XE4_FILM_FIRST };   /* X-Pro3 2.00 */
#else
enum { REC_ICON = 0x3a9, INFO_ICON = 0x70a, FIRST = XE4_FILM_FIRST };
#endif
/* Card film rows (LUT films, lut_cards.c): keys CARDS.. ; their icon C<n> and info tile come from lut_cards.c. */
enum { CARDS = FILM_BODY_FIRST + FILM_BODY_COUNT };
struct icon_record { unsigned short width, height; unsigned int kind; const void *data; };
extern struct icon_record icon_table[];
extern volatile unsigned int film_choice_key;     /* lib/films xpp/choice.c */
const void *film_lut_card_art(unsigned int slot, unsigned int style);   /* lut_cards.c: style 0 picker, 3 info */
int FM_filmAddedEnabled(unsigned int key);        /* lib/films xpp/choice.c (film_sims.h) */

#ifndef XP4_FILMS_NO_ART
#define REC_ICON_RECORD(slug) extern const struct xpp_icon_record film_xe4_##slug##_picker_icon, \
    film_xe4_##slug##_info_icon;
FILM_XE4_ICONS(REC_ICON_RECORD)
#define REC_ICON_DATA(slug) &film_xe4_##slug##_picker_icon,
#define INFO_ICON_DATA(slug) &film_xe4_##slug##_info_icon,
static const struct xpp_icon_record *const rec_icons[XE4_FILM_COUNT] = { FILM_XE4_ICONS(REC_ICON_DATA) };
static const struct xpp_icon_record *const info_icons[XE4_FILM_COUNT] = { FILM_XE4_ICONS(INFO_ICON_DATA) };
typedef char rec_icons_cover_films[sizeof rec_icons / sizeof rec_icons[0] == XE4_FILM_COUNT ? 1 : -1];
#endif

static const void *stock_data[2];
volatile unsigned int film_xe4_rec_icon_swaps;

/* The art `key` shows in place of stock's icon (slot 0 REC, 1 info), or 0 for stock's. */
static const void *film_art(unsigned int slot, unsigned int key)
{
#ifndef XP4_FILMS_NO_ART
    /* A key whose films are off (film-sims hidden, or its set's mod not in the build) develops as PROVIA: PROVIA's art. */
    if (key - FIRST < XE4_FILM_COUNT)
        return FM_filmAddedEnabled(key) ? (slot ? info_icons : rec_icons)[key - FIRST]->data : 0;
#endif
    if (key - CARDS < FILM_BODY_CARDS) return film_lut_card_art(key - CARDS, slot ? 3 : 0);
    return 0;
}

static void sync(unsigned int slot, unsigned int id, unsigned int key)
{
    struct icon_record *record = &icon_table[id];
    const void *want;

    if (!stock_data[slot]) stock_data[slot] = record->data;
    want = film_art(slot, key);
    if (!want) want = stock_data[slot];
    if (record->data != want) {
        record->data = want;
        film_xe4_rec_icon_swaps++;
    }
}

void film_xe4_rec_icon_sync(void)
{
    unsigned int key = film_choice_key;
    sync(0, REC_ICON, key);
    sync(1, INFO_ICON, key);
}
FM_ON(FM_FilmXp4LiveSynced, film_xe4_rec_icon_sync);
