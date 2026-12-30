/* The strip over the live view that chooses the time between the photos of a set, as on the GFX100S. Here are its state and its keys; screen.c draws it and hands over the keys, set.c
 * calls ps_strip_tick every 20 ms. No hook of its own, no loop but the one over the 17 keys, no write outside its own data.
 *
 * A button that carries PIXEL SHIFT STRIP in FUNCTION (Fn) SETTING opens it, but only while the dial or another button can start a set, the plain live view is up and nothing runs; anywhere
 * else in the shooting screens such a button does nothing, and in menus and playback it is stock's. Open: left and right (buttons or focus lever, as in stock's menus) move; MENU/OK, the
 * lever pressed, a button of ours or a half press close it and keep the value; DISP/BACK closes it without a change; 10 s without a key keep the value. Anything that takes the live view
 * away closes it without a change. The keys of the buttons that start a set or a stack come through here too.
 *
 * Two tasks write here: the key scanner's (ps_strip_key) and the timer's (ps_strip_tick). The worst that a key in the middle of a tick can do is to open a strip that the next tick
 * closes again. The UI task only takes it away (ps_strip_gone). */
#include "parts.h"

#define CHOICES 5u
#define REPEAT   0x400u
#define RELEASED 0x800u
#define T_CLOSE  500u                       /* ticks of 20 ms */

/* the buttons in the order of the marks (never change it, it will be stored), then MENU/OK, DISP/BACK and the focus lever */
static const u16 codes[] = {0x21, 0x203D, 2, 4, 5, 3, 0x2023, 0x2026, 0x24, 0x2B, 1, 9, 0x40, 0x3C, 0x3A, 0x3E, 0x42};
enum { FN3_UP = 2, FN4_LEFT, FN5_RIGHT, FN6_DOWN, BUTTONS = 10, OK = 10, BACK, LEVER_LEFT, LEVER_RIGHT, LEVER_UP, LEVER_DOWN, LEVER_PRESS, CODES };
_Static_assert(sizeof(codes) / 2 == CODES, "a code for every key");
#define KEY_S1 7u
#define KEY_S2 8u

static volatile u32 open, place, idle;      /* place: the value under the cursor; idle: ticks since the last key */
static u32 taken;                           /* a bit per entry of codes: we took the press, so its repeats and its release are ours too. Key scanner's task only */

CODE static u32 allowed(void) {
    return ps_ready() && UI_MODE == 3 && UI_PENDING == 0 && UI_STATE == 6 && RECORD_MODE != 0x2D && ps_live_view_up();
}

/* where stock would act on a function button: the live view, plain, magnified or during a press, without a menu */
CODE static u32 shooting_screen(void) {
    u32 state = UI_STATE;
    return UI_MODE == 3 && UI_PENDING == 0 && (state == 6 || state == 7 || state == 0x0D || state == 0x12);
}

CODE u32 ps_strip_allowed(void) {
    return allowed();
}

/* the magnified view that comes when the focus ring is turned, and stays for about 4 s after it (seen on the camera, 12-26). Only a point can be marked there */
CODE u32 ps_strip_magnified(void) {
    return ps_ready() && UI_MODE == 3 && UI_PENDING == 0 && UI_STATE == 7 && RECORD_MODE != 0x2D;
}

CODE static void keep(void) {
    if (open)
        ps_interval_choose(place);
    open = 0;
}

/* the button of the strip where the strip is closed */
CODE static void open_or_mark(void) {
    if ((allowed() || ps_strip_magnified()) && ps_near_far_press())
        return;
    if (!allowed())
        return;
    place = ps_chosen.interval;
    idle = 0;
    open = 1;
}

CODE void ps_strip_press(void) {
    if (open)
        keep();
    else
        open_or_mark();
}

/* every key message, in the key scanner's task. 1 = ours, stock must not see it */
CODE u32 ps_strip_key(u32 message) {
    u32 key = message & ~(REPEAT | RELEASED), i, bit, does;
    if (open && !allowed())
        open = 0;
    if (message == KEY_S1 || message == KEY_S2) {
        keep();
        ps_near_far_hide();
        return 0;
    }
    for (i = 0; i < CODES && codes[i] != key; i++)
        ;
    if (i == CODES)
        return 0;
    bit = 1u << i;
    if (message & (REPEAT | RELEASED)) {
        if (!(taken & bit))
            return 0;
        if (message & RELEASED)
            taken &= ~bit;
        idle = 0;
        return 1;
    }
    taken &= ~bit;
    does = i < BUTTONS ? ps_button(i) : 0;  /* 0 = nothing of ours */
    if (!open) {
        if (does == 0 || !shooting_screen())
            return 0;
        /* in the shooting screens a button of ours never goes on to stock, whatever it does there */
        if (does == 1 + FM_PixelShift_BUTTON_STRIP)
            open_or_mark();
        else
            ps_press(does - 1);
    } else if (i == FN4_LEFT || i == LEVER_LEFT) {             /* the four directions are the strip's own while it is open, also when one of them has opened it */
        if (place > 0)
            place--;
    } else if (i == FN5_RIGHT || i == LEVER_RIGHT) {
        if (place + 1 < CHOICES)
            place++;
    } else if (i == OK || i == LEVER_PRESS || does != 0) {
        keep();
        if (does > 1 + FM_PixelShift_BUTTON_STRIP)
            ps_press(does - 1);
    } else if (i == BACK)
        open = 0;
    else if (i != FN3_UP && i != FN6_DOWN && i != LEVER_UP && i != LEVER_DOWN)
        return 0;                           /* another button: stock's */
    idle = 0;
    taken |= bit;
    return 1;
}

/* every 20 ms */
CODE void ps_strip_tick(void) {
    if (!open)
        return;
    if (!allowed())
        open = 0;
    else if (++idle >= T_CLOSE)
        keep();
}

/* stock sends another screen to the display */
CODE void ps_strip_gone(void) {
    open = 0;
}

/* for the screen: 0 = closed, else 0x100 + the value under the cursor */
CODE u32 ps_strip(void) {
    return open ? 0x100u | place : 0;
}
