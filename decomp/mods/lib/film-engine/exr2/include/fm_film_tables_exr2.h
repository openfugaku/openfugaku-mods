#ifndef FM_FILM_TABLES_EXR2_H
#define FM_FILM_TABLES_EXR2_H

#include "fm_film_engine_exr2.generated.h"
#include "fm_film_still_exr2.h"

/* generate.py's tables of this body (film_engine_exr2.generated.c). */

/* X100VI highlight/shadow rows (generate.py hs_tables). Per row and DR slot:
 * the -2 and +2 anchor records over the neutral one and the +4 over the +2 one
 * at each control, Q10, then the row's neutral record over PROVIA's (the
 * film's base gain at H/S 0); and the first control HIGHLIGHT sets, per slot.
 * Rows FILM_HS_STOCK_COLOR and FILM_HS_STOCK_MONO carry stock films past +2. */
extern const unsigned short film_hs_ratio[FILM_HS_ROWS][4][4][FM_FILM_GAIN_CONTROLS];
/* Each row's D RANGE PRIORITY STRONG record over its DR400 -2/-2 record, Q10. */
extern const unsigned short film_hs_strong[FILM_HS_ROWS][FM_FILM_GAIN_CONTROLS];
extern const unsigned char film_hs_split[4];
/* generate.py. The ported films' X100VI rows at their own 40 controls, carried
 * into this body's input: film_toe_row_of maps a film_hs_ratio row to its
 * index here (0xff: none), film_toe_rows[row][slot] are the anchors at
 * HIGHLIGHT / SHADOW -2, 0, +2 and +4, film_toe_strong the row's D RANGE
 * PRIORITY STRONG record, film_toe_split the first of the 40 controls
 * HIGHLIGHT sets, per slot. FILM_TOE_ROWS is 0 on a body without a metered
 * calibration. */
#define FILM_TOE_STORED (FILM_TOE_ROWS ? FILM_TOE_ROWS : 1)
extern const unsigned char film_toe_row_of[FILM_HS_ROWS];
extern const unsigned char film_toe_split[4];
extern const unsigned short film_toe_rows[FILM_TOE_STORED][4][4][40];
extern const unsigned short film_toe_strong[FILM_TOE_STORED][40];

#endif
