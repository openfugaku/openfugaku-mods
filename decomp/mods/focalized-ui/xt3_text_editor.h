/* The X-T3's text rows (EDIT FILE NAME, CREATE FOLDER, AUTHOR INFO, COPYRIGHT INFO, EDIT CUSTOM
 * NAME) edited with lib/text-entry's keyboard in place of stock's. */
#ifndef FOCALIZED_XT3_TEXT_EDITOR_H
#define FOCALIZED_XT3_TEXT_EDITOR_H

#include "focal_ui.h"

/* 1 when `property` is a text row this editor owns. */
int Focalized_xt3TextEditorHasField(unsigned int property);
/* Opens the keyboard on the string stock holds for `property` (1), with `accent` for its return key
 * (enum Focal_AccentKind); 0 when the property is not a field or the keyboard did not open. */
int Focalized_xt3TextEditorOpen(unsigned int property, unsigned int accent);
int Focalized_xt3TextEditorActive(void);
/* The page closed: an open keyboard is canceled. */
void Focalized_xt3TextEditorClose(void);
/* A key event while the keyboard is up: 1 when it took the event, 0 for the page to handle. */
int Focalized_xt3TextEditorEvent(const struct Focal_Event *event);
/* Declares the keyboard over the page while it is open or sliding away. */
void Focalized_xt3TextEditorScreen(void);

#endif
