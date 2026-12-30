#ifndef FM_QR_ACTION_H
#define FM_QR_ACTION_H
#include "fm_event.h"

/* A SET-UP action requests a single full-press capture from the scanner. */
FM_NOTICE_EVENT(FM_QrActionScanRequested, FM_EVENT_TASK, "menu action", FM_EVENT_MAY_SCHEDULE, 0);

/* A subscriber can claim an unhandled code by setting decide. Labels
 * contain only displayable information. The UI answers exactly once.
 * After approval the subscriber completes asynchronously with 1 or 0. */
struct FM_QrAction {
    const char *title, *message, *accept, *success, *failure;
    char detail[33];
    void (*decide)(int approved, void (*complete)(int success));
};
struct FM_QrActionOffered {
    const unsigned char *code;
    unsigned int length;
    struct FM_QrAction *action;
};
FM_EVENT(FM_QrActionOffered, FM_EVENT_TASK, "QR scanner worker", 0, 0);

/* A dismissed question can never grant permission. Consume the decision
 * before invoking it, so even a synchronous callback cannot answer twice. */
static inline int FM_QrAction_answer(struct FM_QrAction *action, int accepted, int dismissed,
                                     void (*complete)(int))
{
    void (*decide)(int, void (*)(int)) = action->decide;
    if (!decide) return 0;
    int approved = accepted && !dismissed && complete;
    action->decide = 0;
    decide(approved, approved ? complete : 0);
    return approved;
}

#endif
