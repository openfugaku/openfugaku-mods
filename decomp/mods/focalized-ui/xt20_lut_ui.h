/* The X-T20 Focal LUT screens: the FILM SIMULATION strip's LUT choice, its
 * ACROS-style catalog level, the LUT INFO/EDIT page and the I.Q. lock notice.
 *
 * The screens sit over MenuLivePicker's live picker: the strip's LUT option
 * opens the level with body->open_editor, and the level, INFO and INPUT pages
 * are drawn by Focalized_xt20LutEditor in the picker's editor slot. */
#ifndef XT20_LUT_UI_H
#define XT20_LUT_UI_H

#include <stdint.h>

#include "x70_icons.h"

/* The white LUT canister, drawn by artwork_xt20_211.c from its own geometry
 * (owned icon namespace). */
#define XT20_LUT_BADGE_ID X70_ICON_ID(0x9c21d0)

/* The film picker's extra choice. A stock film key is below 0x100. */
#define XT20_LUT_KEY 0x8001u

struct Focal_Event;
struct Focal_Row;
struct Focal_Text;
struct menu_table;

/* 1 when the film picker lists the LUT choice (always, so the empty card
 * still offers the copy hint). Weak: only the X-T20 links the LUT screens. */
int Focalized_xt20LutChoice(void) __attribute__((weak));
/* The LUT choice's card and wheel texts: "LUT / <held name>" and the held
 * LUT's description, or the copy hint. 0 when the choice has no text. */
int Focalized_xt20LutChoiceText(struct Focal_Text *name, struct Focal_Text *description) __attribute__((weak));
/* The wheel focus previews the held LUT. */
void Focalized_xt20LutChoicePreview(void) __attribute__((weak));
/* RIGHT/OK on the wheel's LUT option opens the level; 1 when it did. */
int Focalized_xt20LutOpen(uint32_t key) __attribute__((weak));
/* Drawn in MenuLivePicker's editor slot while a LUT screen is open. */
int Focalized_xt20LutEditor(void) __attribute__((weak));
/* 1 while the level (not a film) owns the picker. */
int Focalized_xt20LutLevelOpen(void) __attribute__((weak));

/* The I.Q. row presentation. `Focalized_xt20LutValue` fills the value of a
 * row the LUT holds (the FILM SIMULATION row's badge and text, or a locked
 * row's LUT); 1 when it did. */
int Focalized_xt20LutValue(const struct menu_table *child, struct Focal_Row *out) __attribute__((weak));
/* 1 for a row the active LUT locks. Weak: the shared menu sources call it,
 * and only the X-T20 links the LUT screens. */
int Focalized_xt20LutRowLocked(const char *label) __attribute__((weak));
/* The I.Q. page asked for the lock notice: drawn by the menu screen. */
void Focalized_xt20LutNoticeRequest(void) __attribute__((weak));
/* Drawn over the menu while the notice is up; 1 while it is. */
int Focalized_xt20LutNoticeScreen(void);
/* The X-T20's xpp_focal_body_notice_screen (xpp/root_menu.h): the LUT notice. */
int xpp_focal_body_notice_screen(void);

/* Resident gates and shared text used by the user-opened page. */
extern unsigned char Focalized_xt20LutLevelVisible, Focalized_xt20LutNoticeVisible;
extern const char Focalized_xt20LutCopyHint[], Focalized_xt20LutChooseHint[];
extern const char Focalized_xt20LutLoadingText[];
void Focalized_xt20LutAppendText(char *out, unsigned int capacity, const char *text);

extern void (*const Focalized_xt20LutOpenPage)(void);
extern void (*const Focalized_xt20LutCancelPage)(void) __attribute__((weak));
extern void (*const Focalized_xt20LutKeepPage)(void) __attribute__((weak));
extern void (*const Focalized_xt20LutPreviewChoice)(void);
extern int (*const Focalized_xt20LutFnKey)(struct Focal_Event *event) __attribute__((weak));
extern int (*const Focalized_xt20LutDrawPage)(void);
extern void (*const Focalized_xt20LutOpenNotice)(void);
extern int (*const Focalized_xt20LutDrawNotice)(void);

#endif
