#ifndef FOCALIZED_XT3_FUJIMOD_ROWS_H
#define FOCALIZED_XT3_FUJIMOD_ROWS_H

/* The rows of the STOCK look's FUJIMOD SET-UP below MENU STYLE, and HIDE FEATURES' page, which
 * xt3_menu_screen.c lists. A body whose menu has the X100VI look's tree shows the mods' rows there
 * instead (xt3_fujimod_setup.c) and takes xt3_fujimod_rows_none.c; the other bodies take
 * xt3_fujimod_rows.c (mod.json). */
enum {
    FOCALIZED_XT3_SETUP_ROWS,     /* FUJIMOD SET-UP: the rows after MENU STYLE */
    FOCALIZED_XT3_SETUP_FEATURES, /* HIDE FEATURES: a SHOW/HIDE row per feature */
};

/* The rows of a list; 0 for none. */
unsigned int Focalized_xt3SetupCount(unsigned int list);
const char *Focalized_xt3SetupLabel(unsigned int list, unsigned int index);
/* The text a row shows at its right: empty for none. */
const char *Focalized_xt3SetupValue(unsigned int list, unsigned int index);
/* 1 when the row opens a page of rows (HIDE FEATURES) instead of a picker of two choices. */
int Focalized_xt3SetupOpensList(unsigned int list, unsigned int index);
/* A picker row's current choice key (0 or 1) and a choice's caption. */
unsigned int Focalized_xt3SetupCurrent(unsigned int list, unsigned int index);
const char *Focalized_xt3SetupChoice(unsigned int list, unsigned int index, unsigned int key);
/* Applies a choice: 0 refused, 1 applied, 2 applied and the camera must not be turned off while it
 * works (the message of Focalized_xt3SetupBusyText). */
int Focalized_xt3SetupApply(unsigned int list, unsigned int index, unsigned int key);
const char *Focalized_xt3SetupBusyText(unsigned int key, unsigned int line);
/* 1 while the change an apply started still works. */
int Focalized_xt3SetupBusy(void);
/* The phase of that change, read before its text, and the report that the text is on the display: the change writes
 * nothing before that. */
unsigned int Focalized_xt3SetupBusyPhase(void);
void Focalized_xt3SetupBusyShown(unsigned int phase);

#endif
