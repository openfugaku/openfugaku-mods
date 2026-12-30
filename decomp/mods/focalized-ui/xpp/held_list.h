/* The Fn button whose hold opened its function list. Stock's list takes that
 * button's press as OK, so a contact that slips under the thumb chose a row
 * before the button was let go (X-T20 2.11 emulator: the rear dial's press
 * lost for 40 ms). The button is out of the list until it has been let go for
 * XPP_HELD_LIST_SETTLE_MS. Pure, so the host test drives it. */
#ifndef XPP_FOCAL_HELD_LIST_H
#define XPP_FOCAL_HELD_LIST_H

#include "x70_menu.h"

enum { XPP_HELD_LIST_SETTLE_MS = 250 };

enum XppHeldListScreen {
    XPP_HELD_LIST_ELSEWHERE,
    XPP_HELD_LIST_SHOOTING, /* the shooting display, where the hold starts */
    XPP_HELD_LIST_OPEN,     /* the function list, or stock on its way to it */
};

struct XppHeldList {
    unsigned int key;         /* the button that went down last, 0 once it is let go */
    unsigned int released_ms;
    unsigned char released;
    unsigned char kept;       /* its press was kept from the list: so is its release */
};

/* 1 when the event is still the hold's and must not reach the list. */
static inline int xpp_held_list_key(struct XppHeldList *held, enum XppHeldListScreen screen,
                                    unsigned int key, unsigned int phase, unsigned int now)
{
    if (screen == XPP_HELD_LIST_SHOOTING) {
        /* Stock's notifications are no button. The dials' presses are, numbered
         * among them. A detent has no release, and a thumb on the dial can turn it. */
        if ((key >= X70_MENU_KEY_NOTIFICATION_MIN && key != XPP_KEY_CMD2_PUSH &&
             key != XPP_KEY_CMD_PUSH_REAR_DIAL) || key == XPP_KEY_CMD_LEFT ||
            key == XPP_KEY_CMD_RIGHT || key == XPP_KEY_CMD2_L || key == XPP_KEY_CMD2_R) return 0;
        if (phase == X70_MENU_KEY_PRESS) *held = (struct XppHeldList){.key = key};
        else if (phase == X70_MENU_KEY_RELEASE && key == held->key) held->key = 0;
        return 0;
    }
    if (!held->key || key != held->key) return 0;
    if (screen != XPP_HELD_LIST_OPEN) {
        /* Let go on another screen, such as stock's list of buttons, which a hold
         * of DISP/BACK opens. The time keeps a slip between screens the hold's. */
        if (phase == X70_MENU_KEY_RELEASE) {
            held->released = 1;
            held->released_ms = now;
            held->kept = 0;
        }
        return 0;
    }
    if (phase == X70_MENU_KEY_RELEASE) {
        const int kept = held->kept;
        held->released = 1;
        held->released_ms = now;
        held->kept = 0;
        return kept;
    }
    if (phase == X70_MENU_KEY_PRESS) {
        if (held->released && now - held->released_ms >= XPP_HELD_LIST_SETTLE_MS) {
            held->key = 0; /* a press of its own */
            return 0;
        }
        held->released = 0;
        held->kept = 1;
        return 1;
    }
    return !held->released;
}

#endif
