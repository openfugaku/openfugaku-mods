#ifndef FM_INPUT_CONTACTS_H
#define FM_INPUT_CONTACTS_H

#include "fm_input.h"

/* Tracks one finger across the controller's samples. The controller's kinds
 * classify a contact; they are not separate gestures, so every coordinate-
 * bearing report enters the same contact stream. Kinds 4 and 10 carry no
 * coordinates and never start a contact. A lift reports UP at the last
 * position, because lifts zero the coordinates. A second contact cancels the
 * tracked finger and ignores the rest until every contact lifts. A contact
 * that changes identity cancels the old one and starts a new one. */
struct FM_InputContactState {
    struct FM_InputTouch last;
    unsigned int identity, tracking, suppress;
};

void FM_Input_contactReset(struct FM_InputContactState *);
/* Up to two records (a CANCEL of the old contact, then the new report) for one
 * controller report: its contact count, kind, contact 0's identity, and
 * `point`, contact 0's position with the report's clocks. */
unsigned int FM_Input_contactReport(struct FM_InputContactState *, unsigned int contacts,
                                    unsigned int kind, unsigned int identity,
                                    const struct FM_InputTouch *point,
                                    struct FM_InputTouch out[2]);
/* Reports were lost: cancel the tracked contact (0 or 1 record) and ignore its
 * identity until a new contact. */
unsigned int FM_Input_contactLost(struct FM_InputContactState *, struct FM_InputTouch out[1]);

#endif
