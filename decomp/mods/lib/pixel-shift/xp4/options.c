/* What the user has chosen, what the function buttons do, and whether a page of a mod's covers the live view. */
#include "parts.h"
#include "fm_mod_pages.h"

X70_SHARED volatile struct FM_PixelShift_Options ps_chosen = {.stack_step = 2};
X70_SHARED static volatile u32 forbidden, unsaved;     /* unsaved: a choice of the user's that `changed` was not told of yet */
static void (*when_changed)(void);
static unsigned int (*ask_buttons)(enum FM_PixelShift_Button);

X70_SHARED volatile u32 ps_page_up;

static void page_changed(const struct FM_ModPageChanged *page) {
    ps_page_up = page->up;
}
FM_ON(FM_ModPageChanged, page_changed);

#define T_REST 25u                          /* ticks of 20 ms without a set, a photo or another choice */

/* every value from outside comes through here */
CODE static void take(struct FM_PixelShift_Options o) {
    if (o.start < FM_PixelShift_STARTS)
        ps_chosen.start = o.start;
    if (o.interval < FM_PixelShift_INTERVALS)
        ps_chosen.interval = o.interval;
    if (o.stack < FM_PixelShift_STACKS)
        ps_chosen.stack = o.stack;
    if (o.stack_step < FM_PixelShift_STEPS)
        ps_chosen.stack_step = o.stack_step;
}

struct FM_PixelShift_Options FM_PixelShift_options(void) {
    struct FM_PixelShift_Options o = {ps_chosen.start, ps_chosen.interval, ps_chosen.stack, ps_chosen.stack_step};
    return o;
}

void FM_PixelShift_choose(struct FM_PixelShift_Options o) {
    take(o);
    unsaved = 1;
}

void FM_PixelShift_restore(struct FM_PixelShift_Options o) {
    if (!unsaved)                           /* the user was faster than the card */
        take(o);
}

void FM_PixelShift_allow(bool yes) {
    forbidden = !yes;
}

void FM_PixelShift_start(void (*changed)(void), unsigned int (*buttons_now)(enum FM_PixelShift_Button)) {
    ask_buttons = buttons_now;
    when_changed = changed;
    ps_start();
}

u32 ps_start_choice(void) {
    return forbidden ? FM_PixelShift_OFF : ps_chosen.start;
}

void ps_interval_choose(u32 interval) {
    if (interval >= FM_PixelShift_INTERVALS || interval == ps_chosen.interval)
        return;
    ps_chosen.interval = (u8)interval;
    unsaved = 1;
}

/* every 20 ms; at_rest: no set, no stack, no photo on its way to the card, no power-off */
void ps_options_tick(u32 at_rest) {
    static u32 rest;
    rest = at_rest && unsaved ? rest + 1 : 0;
    if (rest < T_REST)
        return;
    rest = unsaved = 0;
    when_changed();
}

/* ---------------------------------------------------------------- the buttons. The camera's list FUNCTION (Fn) SETTING says which of them carry our items. The feature may ask for that in
 * the UI task only; the key scanner's task reads the answer here */
#define FIRST_PROPERTY 0x416u               /* of the function buttons */
static const u16 property[] = {0x416, 0x417, 0x418, 0x419, 0x42A, 0x41A, 0x41F, 0x420, 0x421, 0x422};     /* Fn1..Fn6, AE-L, AF-ON, R-DIAL, Q: the order of strip.c */
X70_SHARED static volatile u32 carries[FM_PixelShift_BUTTONS];     /* bits: the places in property */
X70_SHARED static volatile u32 starters;    /* some button or touch gesture starts a set or a stack */

void ps_buttons_look(void) {
    u32 i, what, now, assigned, any = 0;
    if (UI_MODE != 3 || !ask_buttons)
        return;
    for (what = 0; what < FM_PixelShift_BUTTONS; what++) {
        assigned = forbidden ? 0 : ask_buttons((enum FM_PixelShift_Button)what);
        for (i = now = 0; i < sizeof(property) / sizeof(property[0]); i++)
            now |= (assigned >> (property[i] - FIRST_PROPERTY) & 1) << i;
        carries[what] = now;
        if (what != FM_PixelShift_BUTTON_STRIP)
            any |= assigned;
    }
    starters = any != 0;
}

u32 ps_buttons(void) {
    return carries[FM_PixelShift_BUTTON_STRIP];
}

u32 ps_button(u32 bit) {
    u32 what;
    for (what = 0; what < FM_PixelShift_BUTTONS; what++)
        if (carries[what] >> bit & 1)
            return 1 + what;
    return 0;
}

u32 ps_button_starts(void) {
    return starters;
}

void FM_PixelShift_press(enum FM_PixelShift_Button what) {
    if (forbidden)
        return;
    if (what == FM_PixelShift_BUTTON_STRIP)
        ps_strip_press();
    else
        ps_press(what);
}
