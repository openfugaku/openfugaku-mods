/* X-T3 5.11 menu-tree integration for the Tone Curve editor: row lookup and
 * the Xt3ToneCurve menu view. Listed only in mod.json xp4_targets.xt3-511.sources
 * because it depends on MenuStack.h, fm_menu_declare.h and fm_stock_menu_xp4.h. */
#include "xt3_tone_curve.h"
#include "MenuStack.h"
#include "fm_menu_declare.h"
#include "fm_stock_menu_xp4.h"
#include "focal_control.h"
#include <string.h>

/* The tone-curve mod's row is lib/menu's declaration of this name. */
#define XT3_TC_DECLARATION "tone_curve_item"
extern const char *xpp_menu_row_identity(unsigned int key) __attribute__((weak));
extern const struct xpp_menu_item *xpp_menu_item_of_row_key(unsigned int key) __attribute__((weak));

/* The lib/menu item whose row the view's node is, or 0 for a stock row. */
static const struct xpp_menu_item *tc_row_item(uint32_t id)
{
    const unsigned int key = FM_StockMenu_xp4ModKey(id);
    return key && xpp_menu_item_of_row_key ? xpp_menu_item_of_row_key(key) : 0;
}

int Focalized_xt3ToneCurveRow(uint32_t id)
{
    const unsigned int key = FM_StockMenu_xp4ModKey(id);
    const char *identity = key && xpp_menu_row_identity ? xpp_menu_row_identity(key) : 0;
    return identity && !strcmp(identity, XT3_TC_DECLARATION);
}

struct tc_view {
    unsigned char opened;
};

/* The view's page ends when the editor does, whichever way it closed (a hint, the control's own keys). */
static void tc_view_cleanup(void *state)
{
    (void)state;
    Focalized_xt3ToneCurveClose(0);
}

static void tc_view_move(void *context, int delta)
{
    (void)context;
    Focalized_xt3ToneCurveMove(delta < 0 ? 0u : 1u);
}

static void tc_view_step(void *context, int steps, uint8_t dial)
{
    (void)context;
    (void)dial;
    Focalized_xt3ToneCurveStep(steps);
}

static void tc_view_accept(void *context)
{
    (void)context;
    Focalized_xt3ToneCurveClose(1);
}

static void tc_view_cancel(void *context)
{
    (void)context;
    Focalized_xt3ToneCurveClose(0);
}

/* HIGHLIGHT TONE and SHADOW TONE's row as the editor: a page that draws its node whole, over the live
 * image. UP and DOWN and the dial step the focused scale, LEFT and RIGHT change scale, OK keeps the
 * values (each step applied as it was made) and BACK puts the opening values back. */
void Xt3ToneCurve(const struct FM_MenuView *view)
{
    FOCAL_COMPONENT(Xt3ToneCurve) {
        struct tc_view *state = FOCAL_STATE(struct tc_view);
        unsigned int item = 0;
        if (!state || !view) return;
        if (!state->opened) {
            (void)Focalized_xt3ToneCurveProperty(FM_StockMenu_xp4OptionProperty(view->id), &item);
            if (!Focalized_xt3ToneCurveOpen(0u, item, tc_row_item(view->id))) {
                Focalized_MenuStack_requestBack();
                return;
            }
            state->opened = 1;
            Focal_onCleanup(state, tc_view_cleanup);
        }
        if (!Focalized_xt3ToneCurveActive()) {
            Focalized_MenuStack_requestBack();
            return;
        }
        {
            const struct Focal_ControlProps control = {
                .on_move = tc_view_move,
                .on_step = tc_view_step,
                .on_accept = tc_view_accept,
                .on_cancel = tc_view_cancel,
                .context = state,
                .dial_steps = 1,
            };
            FOCAL_CONTROL(FOCAL_ID("control"), &control, .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}) {
                Focalized_xt3ToneCurveScreen();
            }
        }
    }
}
FM_MENU_VIEW(Xt3ToneCurve);
