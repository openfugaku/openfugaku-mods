/* The X-T3 5.11 stock Q menu as data: its tiles and the functions a tile can hold (xt3_quick_model.c). */
#ifndef FOCAL_XT3_QUICK_MODEL_H
#define FOCAL_XT3_QUICK_MODEL_H

#include "focal_components.h"
#include "focal_xpp_menu_model.h"

#define FOCALIZED_XT3_QUICK_TILES 16u

/* The Q popups list a handful of values (SELECT CUSTOM SETTING has eight). Of a longer one (the X-T4's S.S. and
 * color temperature) `choices` holds the rows around the held one, the list taken as a ring. */
#define FOCALIZED_XT3_QUICK_CHOICES 32u
struct Focalized_Xt3QuickTile {
    unsigned int slot;
    unsigned int function;        /* the slot's stock function key (a QMENU_SELECT1 row key) */
    unsigned int item;            /* the QUICK_SELECTABLE row (stock's row state key) the slot resolves to */
    unsigned int property;        /* the setting property the tile edits; 0 when unresolved */
    unsigned int worded;          /* enum Focal_Xt3QuickWords: where the values' words are when they are no artwork */
    unsigned int enumerated;      /* 1 when `choices` is filled: apply them with
                                     Focalized_xppMenuApplyChoice; 0 for an action, slider or
                                     flash tile and a tile without a usable value table */
    unsigned int end_stop;        /* 1 when the dial stops at the first and last choice (an ordered
                                     scale: LCD brightness); 0 when it wraps */
    unsigned int read_back;       /* 1 when stock takes only some choices: a step applies the next
                                     choice and moves on to the one after it unless the setting
                                     reads back as the applied key (FLASH FUNCTION SETTING) */
    unsigned int fixed;           /* 1 when stock's Q screen gives the tile this popup whatever
                                     its slot stores (the X-S10's first tile, the shooting mode):
                                     the tile shows the held value's label and art, lists no
                                     choices and takes no function */
    unsigned int icon;            /* the setting's font icon code point (U+E000..), 0 if none */
    unsigned int label_message;   /* the popup record's word 0: the title's message id */
    unsigned int badge_icon;      /* the current value's popup record word 3: the setting's GVFF
                                     badge id (0xff00....), 0 for none */
    unsigned int value_icon;      /* the same record's word 4: the value's GVFF id, 0 for none */
    unsigned int mod_value;       /* 1 when the value is a mod's choice standing over a stock one
                                     (tone-steps' half steps): stock has the badge and no value
                                     art, so `value` is the value to draw beside the badge */
    char title[FOCAL_TEXT_BYTES]; /* the setting's label, without its icon */
    char value[FOCAL_TEXT_BYTES]; /* the label of the current value; empty when not enumerated */
    struct Focalized_XppChoices choices;
    struct Focalized_XppChoice rows[FOCALIZED_XT3_QUICK_CHOICES];
    /* Each choice's badge and value ids, from the popup record of its key (0 for none, and for the
     * value art a mod's choice copied from the stock one it stands on). */
    unsigned int choice_icon[FOCALIZED_XT3_QUICK_CHOICES][2];
};

/* Tile `slot` of the Q menu as stock builds it (setp of the slot set's first property + slot, then
 * the conv join to the QUICK_SELECTABLE popup). 1 when the slot resolves to a popup, else 0; 0 for a
 * slot at or past Focalized_xt3QuickTileCount. */
/* The same, asking stock about no more values than it takes to draw the tile: what it holds, and whether
 * that can change. `choices` may list values stock leaves out. */
int Focalized_xt3QuickTileBrief(unsigned int slot, struct Focalized_Xt3QuickTile *out);
int Focalized_xt3QuickTile(unsigned int slot, struct Focalized_Xt3QuickTile *out);

/* The tiles of the slot set stock's Q screen shows: 16, or fewer on a body whose Q tile count
 * setting selects a smaller set. */
unsigned int Focalized_xt3QuickTileCount(void);
/* What stock does with SELECT CUSTOM SETTING when its Q menu opens: BASE is held and stands for the
 * settings of this moment, which choosing it after C1..C7 brings back. On the UI task, before the
 * tiles are read. */
void Focalized_xt3QuickHoldBase(void);

/* Firmware-selected movie Q-menu helpers (xt3_quick_movie.c on xt3-511,
 * xt3_quick_movie_none.c on xe4-201 and xs10-311, xt3_quick_movie_sets.c on xt4-212): remaps a QUICK_SELECTABLE item key to its
 * movie pair in movie mode (returns `item` unchanged otherwise), and reports whether `property`
 * is a movie-only Q setting edited via its popup keys. */
unsigned int Focal_xt3QuickMovieItem(unsigned int item);
/* The movie position's own list of slot functions, or 0 where the still pictures' list is the one in use. */
struct menu_table;
const struct menu_table *Focal_xt3QuickMovieList(void);
int Focal_xt3QuickIsMoviePopupProperty(unsigned int property);
/* 1 when the movie position shows a tile of `property` without letting Q change it, for a reason stock's row states only
 * tell while stock's own Q is up. */
int Focal_xt3QuickMovieFixed(unsigned int property);
/* 1 with the key `property` was last given in `*key`, where stock's getter answers the shooting side's value, which
 * follows a moment later. */
int Focal_xt3QuickMovieHeld(unsigned int property, unsigned int *key);
/* A popup whose values are words, not artwork. Stock's Q builds such a popup's rows as it opens; asked here, they are
 * built the same way. The words are ASCII at the address the record's value word holds, or the row's key in decimal. */
enum Focal_Xt3QuickWords { FOCAL_XT3_QUICK_ARTWORK, FOCAL_XT3_QUICK_ASCII, FOCAL_XT3_QUICK_NUMBER };
enum Focal_Xt3QuickWords Focal_xt3QuickWords(const struct menu_table *popup);
/* For the choice apply (choices_apply_setparam.c): writes row (property, key) the way stock's Q does when it is no menu
 * row; 0 when it is one. */
int Focal_xt3QuickMovieApply(const unsigned int *row);
/* SELECT CUSTOM SETTING of the position in use, and the byte in which stock's Q holds its selection while it is up
 * (0..6: C1..C7, 7: BASE; the byte after it is the last one confirmed). Null on a body without one: the setting itself
 * is what is held. */
unsigned int Focal_xt3QuickCustomProperty(void);
volatile unsigned char *Focal_xt3QuickCustomHeld(void);
/* Stock copies the settings in use aside for its Q, where picking BASE takes them back. Nothing where Held is 0. */
void Focal_xt3QuickCustomBaseCopy(void);
/* What a tile of `property` holds: stock's Q selection for SELECT CUSTOM SETTING, else the setting. */
unsigned int Focalized_xt3QuickHeld(unsigned int property);
/* The words of choice `index` of a tile, as Q shows them; 0 when it has none. */
int Focalized_xt3QuickChoiceText(const struct Focalized_Xt3QuickTile *tile, unsigned int index, char *out,
                                 unsigned int capacity);

/* The functions a tile can be assigned: the rows of stock's own EDIT/SAVE QUICK MENU function list,
 * in stock's order, with stock's captions and stock's icon ids (0xff......, 0 for none); the rows lib/menu
 * appends to that list for its entries are not among them, and a body whose edited tile is not located has
 * none. Current is the row tile `slot` holds (the count when it holds none of them); Apply stores row
 * `index` in tile `slot` through stock's applier, as stock's list does, and is 1 when stock holds the row
 * afterward. Assignable is 1 for a tile stock's own edit screen can give a function: 0 for a fixed tile,
 * whose slot stock never writes, and for a slot at or past the tile count. For such a tile Current is the
 * count, and Apply answers 0 and stores nothing. */
int Focalized_xt3QuickAssignable(unsigned int slot);
unsigned int Focalized_xt3QuickAssignCount(void);
int Focalized_xt3QuickAssignOption(unsigned int index, char *title, unsigned int cap, unsigned int *icon);
unsigned int Focalized_xt3QuickAssignCurrent(unsigned int slot);
int Focalized_xt3QuickAssignApply(unsigned int slot, unsigned int index);

#endif
