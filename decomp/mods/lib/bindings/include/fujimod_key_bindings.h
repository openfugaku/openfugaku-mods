/* A button bound to act as another button of the body (key_bindings.def):
 * while shooting, its press goes on to stock as that button's key, with its
 * repeats and release, so stock runs its own behavior for that key. */
#ifndef FUJIMOD_KEY_BINDINGS_H
#define FUJIMOD_KEY_BINDINGS_H

/* The control a binding makes a button act as, or -1 when the binding is no
 * key binding this body offers. */
int bindings_key_control(int binding);
/* The binding's caption ("AE LOCK"), or 0 for no key binding. */
const char *bindings_key_label(int binding);
/* Whether a control can take the binding: a button acting as another one. */
int bindings_key_allowed(int control, int binding);
/* The key filter's answer for a button whose binding is allowed: the press
 * goes on to stock as the target's key while stock is shooting, and a button
 * acting as Q also closes the Q menu, as Q does. 0 leaves the key alone;
 * lib/input carries the repeats and release after a press it sent on. */
int bindings_key_answer(int binding, int pressed);
/* The same answer for a button whose function in FUNCTION (Fn) SETTING is Q
 * and which has no binding of its own; 0 for every other key. */
int bindings_fn_key_answer(unsigned int code, int pressed);

/* What each generation reads of stock. */
int bindings_stock_shooting(void);           /* REC, with no menu open */
int bindings_stock_quick_menu_open(void);    /* stock's Q menu over REC, where Q closes it */
/* Whether the key's Fn button has the function Q. A selector button has it
 * only while shooting: with a menu open it moves the cursor. */
int bindings_stock_fn_quick_menu(unsigned int code);

#endif
