#ifndef FILM_EFFECTS_H
#define FILM_EFFECTS_H
/* Where the photo effects drawn after the film look (HALATION, LIGHT LEAKS,
 * FILM BORDERS, NEGATIVE, DATE STAMP) stand in this body's menu, how their
 * rows are worded there, and the short text a row shows.
 *
 * target/fm_film_effects_form.h, one per generation, answers:
 *   FM_FILM_EFFECTS_PAGES    1: an effect is a page of its rows. 0: this
 *                            menu has no pages under the SHOOTING MENU, and
 *                            the rows stand in it.
 *   FM_FILM_EFFECTS_HOME     the page that lists the effects' pages.
 *   FM_FILM_EFFECTS_LISTED   1 when that is the FILM EFFECTS page page.c declares.
 *   FM_FILM_EFFECTS_WORDING  one of the three below.
 *   FM_FILM_EFFECTS_ONE_ROW  1: an effect with one choice worth making is one row.
 *   FM_FILM_EFFECTS_ASSIGN   what the rows can be assigned to (FM_ASSIGN_*).
 *   FM_FILM_EFFECTS_RECORDS  1: the build writes a lib/menu record, NAME_item, for a row.
 * and, only where HALATION's page stands apart from the others:
 *   FM_FILM_EFFECTS_HALATION_PLACE  its place in the menu. */
#include "fm_action.h"

#define FM_FILM_EFFECTS_SHORT 0      /* a row is named within its page: COLOR */
#define FM_FILM_EFFECTS_NATIVE 1     /* the X-T20 menu's words and shorter lists */
#define FM_FILM_EFFECTS_WHOLE 2      /* a row names its effect too: HALATION COLOR */
#include "target/fm_film_effects_form.h"

/* FM_MENU_ATTACH's place for an effect's page, and for a row of it; `alone`
 * orders the row where there are no pages.
 * An order is a decimal number. */
#define FM_FILM_EFFECTS_PAGE_PLACE(order) IN(FM_FILM_EFFECTS_HOME), ORDER(order)
#ifdef FM_FILM_EFFECTS_HALATION_PLACE
#define FM_FILM_EFFECTS_HALATION_APART 1
#else
#define FM_FILM_EFFECTS_HALATION_APART 0
#define FM_FILM_EFFECTS_HALATION_PLACE FM_FILM_EFFECTS_PAGE_PLACE(10)
#endif
#if FM_FILM_EFFECTS_PAGES
#define FM_FILM_EFFECTS_ROW_PLACE(page, order, alone) IN(page), ORDER(order)
#else
#define FM_FILM_EFFECTS_ROW_PLACE(page, order, alone) IN(shooting), ORDER(alone)
#endif

/* Copy a row's short text into the menu's text buffer. */
void FilmEffects_text(struct FM_Text *out, const char *text);

/* The lib/menu record of a declared row, or 0 where a body's menu has none. */
#if FM_FILM_EFFECTS_RECORDS
struct x70_menu_item;
#define FM_FILM_EFFECTS_RECORD(name) (&name##_item)
#else
#define FM_FILM_EFFECTS_RECORD(name) 0
#endif

/* From an action's `changed`: the page of this row, the lib/menu record the
 * build writes for it, draws again once its choices have closed. */
void FilmEffects_changed(const void *row);

#endif
