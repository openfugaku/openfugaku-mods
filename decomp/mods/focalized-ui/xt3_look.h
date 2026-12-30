/* The X-T3 menu's two looks (MENU STYLE): STOCK, the stock X-T3 menu and Q drawn by FocalUI, and
 * X100VI, the shared menu stack and Q page. What the root and the pages ask of each other. */
#ifndef FOCALIZED_XT3_LOOK_H
#define FOCALIZED_XT3_LOOK_H

struct Focal_Theme;

/* xt3_root.c: rewrite the one theme for the look MENU STYLE names. */
void Focalized_xt3ThemeApply(void);
/* xt3_menu_screen.c: the STOCK look's assignments over the shared theme. */
void Focalized_xt3MenuStockTheme(struct Focal_Theme *theme);
/* xt3_quick_screen.c: the STOCK look's Q screen. */
void Focalized_xt3QuickStockScreen(void);

/* ---- Q's tiles (xt3_quick_screen.c), read on the stock UI task when Q opens and after a change ---- */

enum { FOCALIZED_XT3_Q_LABEL = 64 };
/* A tile as the pages draw it. */
struct Focalized_Xt3QuickCopy {
    unsigned char enumerated;
    unsigned char custom_set; /* SELECT CUSTOM SETTING: titled SELECT, as stock */
    unsigned char mod_value;  /* no stock value art: the caption is drawn beside the badge */
    unsigned char worded;     /* the value is the text `value` beside the badge */
    char glyph[4];            /* the setting's font icon as UTF-8, empty for none */
    char badge_art[5];        /* the badge and value GVFF art as QUICK glyph text, empty for none */
    char value_art[5];
    char neighbor_art[13];    /* the previous and next choice's badge and value art, to prefetch */
    char title[FOCALIZED_XT3_Q_LABEL];
    char value[FOCALIZED_XT3_Q_LABEL];
    int current;              /* the value's choice index, -1 for a tile that is not enumerated */
};
struct Focalized_Xt3QuickTile;
/* Tile `slot`'s copy; null before Q first opens. */
const struct Focalized_Xt3QuickCopy *Focalized_xt3QuickCopy(unsigned int slot);
/* Counts the changes of the copies and the focus. */
unsigned int Focalized_xt3QuickGeneration(void);
/* Tile `slot` read from stock again, with its choices; null when it is not enumerated. The record is
 * the one the tiles are read into: it holds until the next read. */
const struct Focalized_Xt3QuickTile *Focalized_xt3QuickChoices(unsigned int slot);
/* The columns the tiles stand in: 4, and 2 where stock lays a set of four out two by two. */
unsigned int Focalized_xt3QuickColumns(void);
/* Focus tile `slot`. */
void Focalized_xt3QuickFocusSet(unsigned int slot);
/* 1 while a frame is between its start and its showing. */
int Focalized_xt3QuickFrameInFlight(void);
/* The d-pad's move through the 4-column grid, and one rear dial step of the focused tile (1 when it
 * changed and a frame may show it now). */
void Focalized_xt3QuickMove(int columns, int rows);
int Focalized_xt3QuickStep(int direction);

/* ---- MENU STYLE X100VI's Q page data (xt3_q_content.c, focal_q_menu.h over the tiles) ---- */

/* Q opened: take the page's block (1) and read the tiles into it. On the stock UI task. */
int Focalized_xt3QContentOpen(void);
/* After a change: read the tiles again when they changed and step the value strip toward the value it
 * settled on; `live` is 0 while EDIT/SAVE QUICK MENU covers the tiles. 1 when the page shows something
 * new. */
int Focalized_xt3QContentSample(int live);
struct Focalized_QContent;
const struct Focalized_QContent *Focalized_xt3QContent(void);

/* ---- The Q page (xt3_q_page.c): both looks' Q, its keys and the Q hold ---- */

/* `serial` names the opening; `opened_ms` is the runtime ms of the Q press that opened Q from the
 * shooting display, which holds on into EDIT/SAVE QUICK MENU, and `pressed` is 1 for such an opening. */
struct Focalized_Xt3QPageProps {
    unsigned int serial, opened_ms;
    unsigned char pressed;
};
void Focalized_xt3QPage(const struct Focalized_Xt3QPageProps *props);
/* xt3_root.c: 1 while the Q key is down; close Q (the page's own BACK, OK and Q release). */
int Focalized_xt3RootQDown(void);
void Focalized_xt3RootClose(void);


void Focalized_xt3RequestClose(void);


/* xt3_quick_screen.c: a tile's values over Q, as stock's popup (OK or a tap on the tile). */
struct Focalized_Xt3QuickAssignState {
    unsigned int open, slot, row, top, count, apply_count;
    unsigned int dimmed; /* bit n: row n is drawn dimmed (stock refuses it); rows from 32 are not marked */
};
extern volatile struct Focalized_Xt3QuickAssignState Focalized_xt3QuickAssignState;

int Focalized_xt3QuickAssignActive(void);
int Focalized_xt3QuickValuesOpen(unsigned int slot);
void Focalized_xt3QuickAssignClose(void);
void Focalized_xt3QuickAssignMove(int delta);
int Focalized_xt3QuickAssignSelect(void);

/* xt3_quick_screen.c: the focused Q tile. */
unsigned int Focalized_xt3QuickFocus(void);
/* xt3_quick_screen.c: read every Q tile again and publish them (after the editor changed a slot). */
void Focalized_xt3QuickReread(void);

/* EDIT/SAVE QUICK MENU over Q (xt3_quick_edit.c): a Q hold, or a long touch on a tile, opens the
 * sixteen slots at the focused tile; OK opens the slot's functions. The page is drawn by the shared
 * q_assignment_view.c; its keys arrive here from xt3_root.c. Everything it holds is taken from the
 * graphics pool when it opens and given back when it closes. */
enum { XT3_QUICK_EDIT_CLOSED, XT3_QUICK_EDIT_SLOTS, XT3_QUICK_EDIT_CHOICES };
/* What tests read: the page, the focused slot, the focused and current function of the open slot,
 * how many functions there are, and how many assignments were applied (and refused); then, for the
 * last Q press on Q (xt3_root.c), the camera-clock ms from the press to the hold firing (0 when it
 * did not) and to the release. */
struct Focalized_Xt3QuickEditState {
    unsigned int page, slot, cursor, count, apply_count, apply_refused;
    int current;
    unsigned int held_ms, released_ms;
};
extern volatile struct Focalized_Xt3QuickEditState Focalized_xt3QuickEditState;

int Focalized_xt3QuickEditActive(void);
/* Opens the slots at `slot`; runs on the stock UI task. 1 when the page opened. */
int Focalized_xt3QuickEditOpen(unsigned int slot);
/* Back to Q's tiles, from either page. */
void Focalized_xt3QuickEditClose(void);
/* Run once on the UI task after the page is left; null forgets it. */
void Focalized_xt3QuickEditThen(void (*left)(void));
struct Focal_Event;
/* One key event while the page is open; 1 when it changed what the page shows. */
int Focalized_xt3QuickEditEvent(const struct Focal_Event *event);
/* Layout: the page, while it is open. */
void Focalized_xt3QuickEditScreen(void);

#endif
