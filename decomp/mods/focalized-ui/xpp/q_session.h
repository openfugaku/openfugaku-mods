/* The key policy of the Focal-owned Q session (targets defining
 * XPP_FOCAL_Q_SESSION): what each key does while the page holds the Q
 * transaction of stock's menu controller. Pure, so the host test drives it.
 * Stock's Q screen is not open beneath the page, so each control is answered
 * here as stock's Q answers it (emulator, stock Q): the shutter, PLAY and the
 * mode controls end the session keeping the applied values and then go on to
 * stock; the function buttons and dial presses do nothing; everything else
 * (the eye sensor, VIEW MODE, the flash, rings, stock's own events) is stock's
 * and leaves Q open. */
#ifndef XPP_FOCAL_Q_SESSION_H
#define XPP_FOCAL_Q_SESSION_H

#include "x70_menu.h"

/* Stock's Q controller commands (context 2) and the reasons stock records. */
enum {
    XPP_Q_COMMAND_OPEN = 1,
    XPP_Q_COMMAND_CLOSE = 2,
    XPP_Q_COMMAND_DIAL_NEXT = 8,
    XPP_Q_COMMAND_DIAL_PREVIOUS = 9,
    XPP_Q_COMMAND_LEFT = 0x52,
    XPP_Q_COMMAND_RIGHT = 0x53,
    XPP_Q_COMMAND_UP = 0x54,
    XPP_Q_COMMAND_DOWN = 0x55,
    XPP_Q_COMMAND_LIST_NEXT = 4,
    XPP_Q_COMMAND_LIST_PREVIOUS = 5,
    XPP_Q_COMMAND_LIST_ENTER = 0x16,
    XPP_Q_COMMAND_LIST_LEAVE = 0x17,
    XPP_Q_REASON_STEP = 1,
    XPP_Q_REASON_REVERT = 0x22,
    XPP_Q_REASON_LEAVE = 0x23,
    XPP_Q_REASON_CLOSE = 0x25,
    XPP_Q_CONTEXT_Q = 2,
    XPP_Q_CONTEXT_EDITOR = 0x61, /* EDIT/SAVE QUICK MENU: the sixteen slots */
    XPP_Q_CONTEXT_CHOICES = 0x7c, /* its list of functions for one slot */
};

enum XppQKeyAction {
    XPP_Q_KEY_STOCK,   /* not the session's: goes on, Q stays open */
    XPP_Q_KEY_LEAVE,   /* end the session, then stock's */
    XPP_Q_KEY_SWALLOW, /* the session's key, with nothing to do on this event */
    XPP_Q_KEY_COMMAND, /* run *command with the step reason */
    XPP_Q_KEY_CLOSE,   /* OK or BACK: close keeping the values */
    XPP_Q_KEY_Q_DOWN,  /* Q pressed: the hold starts */
    XPP_Q_KEY_Q_UP,    /* Q released */
};

/* The auto lever and the drive dial's own exposure modes. */
static inline int xpp_q_key_mode_control(unsigned int key)
{
    if (key >= XPP_KEY_DRV_ONE && key <= XPP_KEY_DRV_BKT2) return 0;
    return (key >= XPP_KEY_RL_AUTO && key <= XPP_KEY_DRV_FILTER) ||
        (key >= XPP_KEY_DRV_PANO && key <= XPP_KEY_DRV_MOV);
}

/* The controls stock's Q closes for: the shutter, PLAY, power and the mode
 * controls. The drive dial's other detents keep Q open. */
static inline int xpp_q_key_leaves(unsigned int key)
{
    return key == XPP_KEY_S1 || key == XPP_KEY_S2 || key == XPP_KEY_K_PLAY ||
        key == XPP_KEY_POWER || xpp_q_key_mode_control(key);
}

/* The controls stock's Q ignores, which its shooting screen would act on. */
static inline int xpp_q_key_ignored(unsigned int key)
{
    return key == XPP_KEY_FN1 || key == XPP_KEY_DELETE || key == XPP_KEY_AE_LOCK ||
        key == XPP_KEY_AF_LOCK || key == XPP_KEY_CMD_PUSH || key == XPP_KEY_CMD2_PUSH ||
        key == XPP_KEY_CMD_PUSH_REAR_DIAL;
}

/* tone_tile: the tone curve's tile is focused. Its own key filter runs after
 * Focal's and takes every phase of a dial detent (the dial picks the axis), so
 * the event only passes through here and never reaches stock. */
static inline enum XppQKeyAction xpp_q_key_action(unsigned int key, unsigned int phase,
                                                  int tone_tile, unsigned int *command)
{
    const int press = phase == X70_MENU_KEY_PRESS;
    const int held = press || phase == X70_MENU_KEY_REPEAT;
    unsigned int move = 0, dial = 0;
    *command = 0;
    if (key == XPP_KEY_UP) move = XPP_Q_COMMAND_UP;
    else if (key == XPP_KEY_DOWN) move = XPP_Q_COMMAND_DOWN;
    else if (key == XPP_KEY_LEFT) move = XPP_Q_COMMAND_LEFT;
    else if (key == XPP_KEY_RIGHT) move = XPP_Q_COMMAND_RIGHT;
    if (move) {
        if (!held) return XPP_Q_KEY_SWALLOW;
        *command = move;
        return XPP_Q_KEY_COMMAND;
    }
    if (key == XPP_KEY_CMD_RIGHT || key == XPP_KEY_CMD2_R) dial = XPP_Q_COMMAND_DIAL_NEXT;
    else if (key == XPP_KEY_CMD_LEFT || key == XPP_KEY_CMD2_L)
        dial = XPP_Q_COMMAND_DIAL_PREVIOUS;
    if (dial) {
        if (tone_tile) return XPP_Q_KEY_STOCK;
        /* A detent is a press; stock sends no release for the front dial. */
        if (!press) return XPP_Q_KEY_SWALLOW;
        *command = dial;
        return XPP_Q_KEY_COMMAND;
    }
    if (key == XPP_KEY_EXE_M || key == XPP_KEY_DISP_B)
        return press ? XPP_Q_KEY_CLOSE : XPP_Q_KEY_SWALLOW;
    if (key == XPP_KEY_K_Q) {
        if (press) return XPP_Q_KEY_Q_DOWN;
        return phase == X70_MENU_KEY_RELEASE ? XPP_Q_KEY_Q_UP : XPP_Q_KEY_SWALLOW;
    }
    if (xpp_q_key_ignored(key)) return XPP_Q_KEY_SWALLOW;
    return press && xpp_q_key_leaves(key) ? XPP_Q_KEY_LEAVE : XPP_Q_KEY_STOCK;
}

/* The page's own EDIT/SAVE QUICK MENU, on its slots or (choices) on one slot's
 * list of functions: the commands stock's editor gives for the same keys
 * (emulator traces). A list move applies the function under the cursor; OK
 * keeps it and BACK puts the old one back. CLOSE is the editor's END. A LEAVE
 * by the shutter or PLAY keeps the function, as stock's does; one by a mode
 * control (xpp_q_key_mode_control), for which stock's editor would stay open,
 * puts the old one back. */
static inline enum XppQKeyAction xpp_q_editor_key_action(unsigned int key, unsigned int phase,
                                                         int choices, unsigned int *command,
                                                         unsigned int *reason)
{
    const int press = phase == X70_MENU_KEY_PRESS;
    const int held = press || phase == X70_MENU_KEY_REPEAT;
    unsigned int move = 0;
    *command = 0;
    *reason = XPP_Q_REASON_STEP;
    if (key == XPP_KEY_UP) move = choices ? XPP_Q_COMMAND_LIST_PREVIOUS : XPP_Q_COMMAND_UP;
    else if (key == XPP_KEY_DOWN) move = choices ? XPP_Q_COMMAND_LIST_NEXT : XPP_Q_COMMAND_DOWN;
    else if (key == XPP_KEY_LEFT) move = choices ? 0u : XPP_Q_COMMAND_LEFT;
    else if (key == XPP_KEY_RIGHT) move = choices ? 0u : XPP_Q_COMMAND_RIGHT;
    else if (key == XPP_KEY_CMD2_R && press) move = choices ? XPP_Q_COMMAND_LIST_NEXT : 0u;
    else if (key == XPP_KEY_CMD2_L && press) move = choices ? XPP_Q_COMMAND_LIST_PREVIOUS : 0u;
    if (move && held) {
        *command = move;
        return XPP_Q_KEY_COMMAND;
    }
    if (key == XPP_KEY_UP || key == XPP_KEY_DOWN || key == XPP_KEY_LEFT || key == XPP_KEY_RIGHT ||
        key == XPP_KEY_CMD_RIGHT || key == XPP_KEY_CMD_LEFT || key == XPP_KEY_CMD2_R ||
        key == XPP_KEY_CMD2_L || key == XPP_KEY_K_Q || xpp_q_key_ignored(key))
        return XPP_Q_KEY_SWALLOW;
    if (key == XPP_KEY_EXE_M || key == XPP_KEY_DISP_B) {
        if (!press) return XPP_Q_KEY_SWALLOW;
        if (!choices && key == XPP_KEY_DISP_B) return XPP_Q_KEY_CLOSE;
        *command = choices ? XPP_Q_COMMAND_LIST_LEAVE : XPP_Q_COMMAND_LIST_ENTER;
        *reason = key == XPP_KEY_EXE_M ? XPP_Q_REASON_CLOSE : XPP_Q_REASON_REVERT;
        return XPP_Q_KEY_COMMAND;
    }
    return press && xpp_q_key_leaves(key) ? XPP_Q_KEY_LEAVE : XPP_Q_KEY_STOCK;
}

#endif
