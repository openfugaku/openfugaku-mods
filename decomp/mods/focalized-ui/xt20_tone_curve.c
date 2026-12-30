/* Resident state and input for the X-T20 tone curve page. */
#include "xt20_tone_curve_page.h"
#include "focal_ui.h"

extern int tone_curve_xpp_open(void) __attribute__((weak));
extern int tone_curve_xpp_is_open(void) __attribute__((weak));
extern int tone_curve_xpp_selected(void) __attribute__((weak));
extern int tone_curve_xpp_value(unsigned int item) __attribute__((weak));
extern int tone_curve_xpp_select(unsigned int item) __attribute__((weak));
extern int tone_curve_xpp_step(unsigned int item, int delta) __attribute__((weak));
extern int tone_curve_xpp_keep(void) __attribute__((weak));
extern int tone_curve_xpp_cancel(void) __attribute__((weak));
extern int tone_curve_xpp_row(unsigned int key) __attribute__((weak));

static unsigned char xt20_tone_curve_open;

int Focalized_xt20ToneCurveAvailable(void)
{
    return tone_curve_xpp_open && tone_curve_xpp_is_open && tone_curve_xpp_value &&
        tone_curve_xpp_step && tone_curve_xpp_row;
}

/* The row `key` is the mod's: open Focal's page for it; 1 when this page took it.
 * Runs in a key handler, so the page's control takes the keys at once. */
int Focalized_xt20ToneCurveOpen(unsigned int key)
{
    if (!Focalized_xt20ToneCurveAvailable() || xt20_tone_curve_open) return 0;
    if (!tone_curve_xpp_row(key)) return 0;
    if (!tone_curve_xpp_open()) return 0;
    xt20_tone_curve_open = 1;
    Focal_Control_takeFocus(CLAY_ID("focalized-xt20-tone-curve").id);
    return 1;
}

int Focalized_xt20ToneCurveActive(void) { return xt20_tone_curve_open != 0; }

void Focalized_xt20ToneCurveReset(void) { xt20_tone_curve_open = 0; }

extern void FM_XppFocal_menuInvalidate(void);

static void close_page(void)
{
    xt20_tone_curve_open = 0;
    /* The row's value is the mod's summary: read it again. */
    FM_XppFocal_menuInvalidate();
    Focal_Control_returnFocus(CLAY_ID("focalized-xt20-tone-curve").id);
    Focal_invalidateCurrent();
}

static void keep_page(void *context)
{
    (void)context;
    if (tone_curve_xpp_keep) (void)tone_curve_xpp_keep();
    close_page();
}

static void cancel_page(void *context)
{
    (void)context;
    if (tone_curve_xpp_cancel) (void)tone_curve_xpp_cancel();
    close_page();
}

void Focalized_xt20ToneCurveApply(void) { keep_page(0); }
void Focalized_xt20ToneCurveBack(void) { cancel_page(0); }

/* LEFT/RIGHT: the other scale. */
static void move_axis(void *context, int delta)
{
    (void)context;
    if (delta && tone_curve_xpp_select &&
        tone_curve_xpp_select(delta < 0 ? 0u : 1u)) Focal_invalidateCurrent();
}

/* UP/DOWN and a dial without its own axis: one step of the focused scale. */
static void step_axis(void *context, int steps, uint8_t dial)
{
    int selected;
    (void)context;
    (void)dial;
    if (!steps || !tone_curve_xpp_selected || !tone_curve_xpp_step) return;
    selected = tone_curve_xpp_selected();
    if (tone_curve_xpp_step((unsigned int)selected, steps)) Focal_invalidateCurrent();
}

const struct Focal_ControlProps Focalized_xt20ToneCurveControl = {
    .on_move = move_axis,
    .on_step = step_axis,
    .on_accept = keep_page,
    .on_cancel = cancel_page,
    .dial_steps = 1,
};

void Focalized_xt20ToneCurveMove(unsigned int item)
{
    if (tone_curve_xpp_select && tone_curve_xpp_select(item)) Focal_invalidateCurrent();
}

/* One step of `item` (the page's focus follows), or of the focused scale. */
void Focalized_xt20ToneCurveStepItem(unsigned int item, int delta)
{
    if (!xt20_tone_curve_open || !delta || !tone_curve_xpp_step) return;
    (void)Focalized_xt20ToneCurveMove(item);
    if (tone_curve_xpp_step(item, delta)) Focal_invalidateCurrent();
}

void Focalized_xt20ToneCurveStep(int delta)
{
    int selected;
    if (!xt20_tone_curve_open || !delta || !tone_curve_xpp_selected || !tone_curve_xpp_step) return;
    selected = tone_curve_xpp_selected();
    if (tone_curve_xpp_step((unsigned int)selected, delta)) Focal_invalidateCurrent();
}

void Focalized_xt20ToneCurveScreen(void)
{
    if (xt20_tone_curve_open && &Focalized_xt20ToneCurveDrawPage && Focalized_xt20ToneCurveDrawPage)
        Focalized_xt20ToneCurveDrawPage();
}
