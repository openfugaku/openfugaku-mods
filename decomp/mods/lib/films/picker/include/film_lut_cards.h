/* lib/films LUT film rows (X-Pro3 2.00: xpro3-200-xp4/lut_cards.c), for the feature that provides LUT films. The
 * provider names up to ten rows (film_lut_names, film_lut_details, then film_lut_count) and calls film_register_cards;
 * each row is a FILM SIMULATION choice that develops as plain PROVIA, and processing records the row in effect in
 * film_lut_selected (-1: none). */
#ifndef FILM_LUT_CARDS_H
#define FILM_LUT_CARDS_H

#include "fm_event.h"
extern volatile int film_lut_selected; /* lib/film-engine/xp4 */

extern char film_lut_names[][24];
extern char film_lut_details[][48];
extern volatile unsigned int film_lut_count;
void film_register_cards(void);

/* The LUT film row live view develops with changed (row: film_lut_selected, -1 none), also while the FILM SIMULATION
 * picker's cursor moves over the rows. lib/films notices it in live view's slot computation and emits this on its
 * work item, after it has brought the rows and the sub monitor up to date; nothing runs while the row stays. A
 * provider puts the row's table in effect here. */
struct FM_FilmLutSelected {
    int row;
};
FM_EVENT(FM_FilmLutSelected, FM_EVENT_TASK, "lib/films' work item", 0, 0);

/* Supplied by the provider (lib/films reads them only if it is linked):
 * - film_lut_number[k]: row k's number n, shown as its name C<n> and icon;
 * - film_lut_submon_box: 1 if row `row` has a sub monitor box; with out (176 x 176, 4 bits a pixel, 88 bytes a row,
 *   holding PROVIA's box), the row's box is drawn there. */
extern volatile unsigned char film_lut_number[];
int film_lut_submon_box(int row, unsigned char *out);

#endif
