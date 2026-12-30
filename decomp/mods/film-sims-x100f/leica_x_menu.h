/* LEICA X "menus tell the truth": the one place the built-in LEICA X film's baked-in values are named for the menus.
 * While LEICA X is the main film, the rows below read these texts, dimmed, and refuse their choices (nothing is written).
 * Read by film-sims-x100f/persist.c (the stock I.Q. rows) and color-chrome/xpp (its two rows). If the film's nominal baked
 * settings change, edit them here only; the hooks do not depend on the film's matrix or chroma numbers.
 */
#ifndef LEICA_X_MENU_H
#define LEICA_X_MENU_H
#define LEICA_X_FILM_COLOR "+2 (SIM)"           /* stock COLOR row */
#define LEICA_X_FILM_HIGHLIGHT "-1 (SIM)"       /* stock HIGHLIGHT row (hidden on a card with tone-curve) */
#define LEICA_X_FILM_TONE_H "H-1 (SIM)"          /* TONE CURVE row: "H-1 (SIM) S<shadow>" */
#define LEICA_X_FILM_SCREEN_HIGHLIGHT "-1 (SIM)" /* the tone-curve screen's HIGHLIGHTS value */
#define LEICA_X_HEADING_WB "SIM ADDS WB R+1 B-2"   /* COLOR CHROME page headings (blank on other films) */
#define LEICA_X_HEADING_HIGHLIGHT "SIM ADDS HIGHLIGHT -1"
#define LEICA_X_HEADING_COLOR "SIM ADDS COLOR +2"
#define LEICA_X_FILM_WB_SHIFT "R+1 B-2 (SIM)"   /* no WB SHIFT row on this body's I.Q. list: not shown */
#define LEICA_X_FILM_CHROME "STRONG (SIM)"      /* COLOR CHROME and CHROME FX BLUE */
#endif
