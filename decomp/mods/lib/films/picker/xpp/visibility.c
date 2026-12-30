/* Hidden films in the stock lists of the X-Processor bodies. lib/films holds the hidden set; this
 * takes a hidden row's keys out of the FILM SIMULATION lists (xpp_menu_stock_filter), except the row
 * the setting shows. A filter group (ACROS, MONOCHROME) is one row, as the body's I.Q. picker and Fn
 * chooser offer it, and leaves when all of its films are hidden. Stored selections stay as they are:
 * a hidden film stays selected and develops as before. */
#include "x70mod.h"
#include "x70_menu.h"
#include "xpp_menu_stock.h"
#include "film_sims.h"
#include "fm_film_list_rows.h"
#include "fm_film_xpp_choices.h"
#include "fm_films.h"

FM_NOTICE_EVENT_DEFINE(FM_FilmRowsHidden);

#ifndef FILM_BODY_SD_CARD_FILM
#define FILM_BODY_SD_CARD_FILM(id) (id)
#endif

static int row_hidden(unsigned int row)
{
    const struct film_row *films = &film_rows_of_body[row];
    unsigned int i;
    for (i = 0; i < films->id_count; ++i)
        if (!FM_Films_hidden(films->ids[i])) return 0;
    return 1;
}

#if FILM_BODY_CARDS && !defined(XPP_FILM_CARD_SNAPSHOTS)
extern unsigned char film_card_ids[FILM_BODY_CARDS] __attribute__((weak));  /* cards.c, where the body has it */
#endif
/* The SD card number of the film a key shows, or -1. */
static int sd_card_film(unsigned int key)
{
#if FILM_BODY_CARDS && !defined(XPP_FILM_CARD_SNAPSHOTS)
    /* During media removal the menu still shows the published rows. */
    unsigned int slot = key - FILM_CHOICE_CARD_FIRST;
    return film_card_ids && slot < film_card_count && slot < FILM_BODY_CARDS ? film_card_ids[slot] : -1;
#else
    return FM_filmCardIdForKey(key);
#endif
}

int FM_filmChoiceHidden(unsigned int key, unsigned int current)
{
    int id = sd_card_film(key), row;
    if (id >= 0) return key != current && FM_Films_hidden(FILM_BODY_SD_CARD_FILM((unsigned int)id));
    row = FM_FilmGroups_filterCandidate(film_rows_of_body, film_rows_of_body_count, key, current);
    return row >= 0 && row_hidden((unsigned int)row);
}

static X70_SHARED volatile int posted;
static void layout(void)
{
    /* Clear the flag first, so that a change during the layout queues another turn. */
    posted = 0;
    xpp_menu_stock_relayout(FILM_BODY_PROPERTY);
}

/* What the lists leave out now, to tell a change of the hidden set from other changes. */
struct hidden_rows { unsigned int rows, sd_card; };
static struct hidden_rows hidden_now(void)
{
    struct hidden_rows now = {0, 0};
    unsigned int i;
    for (i = 0; i < film_rows_of_body_count; ++i) now.rows |= (unsigned int)row_hidden(i) << i;
    for (i = 0; i <= FILM_USER_LAST - FILM_USER_FIRST; ++i)
        now.sd_card |= (unsigned int)FM_Films_hidden(FILM_BODY_SD_CARD_FILM(FILM_USER_FIRST + i)) << i;
    return now;
}

static void films_changed(const struct FM_FilmsChanged *event)
{
    static X70_SHARED struct hidden_rows shown;
    const struct hidden_rows now = hidden_now();
    (void)event;
    if (now.rows == shown.rows && now.sd_card == shown.sd_card) return;
    shown = now;
    xpp_menu_stock_filter(FILM_BODY_PROPERTY, FM_filmChoiceHidden);
    /* A refused post leaves the filter waiting for the next stock checkpoint. */
    if (!posted) {
        posted = 1;
        if (x70_menu_post(layout) < 0) posted = 0;
    }
    FM_FilmRowsHidden_emit();
}
FM_ON(FM_FilmsChanged, films_changed);
