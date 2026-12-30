#ifndef FOCALIZED_MENU_MODAL_H
#define FOCALIZED_MENU_MODAL_H

/* What the libraries of the page on top of the menu have open over it: a
 * dialog, a text keyboard, or the keyboard's alert over the keyboard. The
 * body reads them from its libraries and passes input back; the menu only
 * presents them (MenuModal). */

struct Focal_Confirmation;
struct Focal_Keyboard;
struct Focal_KeyboardDelegate;

enum Focalized_PageDialog {
    FOCALIZED_PAGE_DIALOG_NONE,
    FOCALIZED_PAGE_DIALOG_CONFIRM, /* accept or cancel */
    FOCALIZED_PAGE_DIALOG_NOTICE,  /* one action */
    FOCALIZED_PAGE_DIALOG_REVIEW,  /* one of two actions, or cancel */
    FOCALIZED_PAGE_DIALOG_ALERT,   /* one action, a plain alert (the keyboard's) */
};

/* An answer that chooses no action: the dialog was dismissed. */
#define FOCALIZED_MENU_MODAL_DISMISSED 2u

/* The open dialog (enum Focalized_PageDialog); with `out`, its content and in
 * `*focus` the action it focuses. The keyboard's alert, when it shows one, is
 * an alert. */
int Focalized_menuModalDialog(struct Focal_Confirmation *out, unsigned int *focus);
/* The open dialog's answer: action 0 or 1, or FOCALIZED_MENU_MODAL_DISMISSED. */
void Focalized_menuModalAnswer(unsigned int answer);
/* 1 while a keyboard is open, filled into `out` when given; else 0. */
int Focalized_menuModalKeyboard(struct Focal_Keyboard *out);
/* Its touches and buttons, called with any context. */
extern const struct Focal_KeyboardDelegate Focalized_menuModalKeyboardDelegate;

#endif
