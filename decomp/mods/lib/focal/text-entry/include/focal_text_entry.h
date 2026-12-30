#ifndef FOCAL_TEXT_ENTRY_H
#define FOCAL_TEXT_ENTRY_H

#include "Confirmation.h"
#include "TextKeyboard.h"
#include "focal_ui.h"

/* Backing storage lives with the host menu. */
struct Focal_TextEntryOverlay {
    struct Focal_Keyboard keyboard;
    struct Focal_Confirmation alert;
    unsigned char open, shown;
    unsigned char alert_open, alert_shown;
};

/* Returns nonzero when the editor handled the event. */
int Focal_TextEntryEvent(const struct Focal_Event *event, unsigned int hold_key,
                         unsigned int delete_key);
void Focal_TextEntryScreen(struct Focal_TextEntryOverlay *overlay, unsigned int accent,
                           unsigned int hold_key, unsigned int delete_key);

#endif
