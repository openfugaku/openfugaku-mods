/* The X-T3's Q page in either look: MENU STYLE STOCK draws the stock Q screen (xt3_quick_screen.c),
 * X100VI the shared Q page (q_menu_view.c over xt3_q_content.c). The page owns the root responder
 * while it is up, as the menu stack does for the menu: xt3_root.c dispatches the keys it lets through.
 *
 * The Q key's press, as stock's Q takes it: a short press closes Q, a hold of
 * Focalized_inputQEditHoldMs opens EDIT/SAVE QUICK MENU at the focused tile, and a press on that
 * page returns to Q's tiles. The press that opened Q from the shooting display holds on the same
 * way, timed from that press.
 *
 * In the STOCK look OK (and the lever's and rear dial's press) opens the focused tile's values, as a
 * tap does (Focalized_xt3QuickValuesOpen); while they are open the keys move along them, OK applies
 * the focused one and BACK closes them. */
#include "focal_components.h"
#include "fm_focal_host.h"
#include "focal_timer.h"
#include "focal_ui.h"
#include "input_profile.h"
#include "q_menu_view.h"
#include "xt3_look.h"
#include "xt3_menu_style.h"

enum xt3_q_key {
    XT3_Q_KEY_UP,
    XT3_Q_KEY_OPENING, /* the press that opened Q: it may open EDIT/SAVE QUICK MENU, never close Q */
    XT3_Q_KEY_HOLDING, /* pressed on Q's tiles: the hold timer runs */
    XT3_Q_KEY_TAKEN,   /* the rest of this press does nothing */
};

struct xt3_q_page {
    unsigned int serial, opened_ms, pressed_ms;
    uint32_t hold_id;
    /* working: the after-frame work is registered; armed: the opening press's hold timer runs. */
    unsigned char q_key, shared, working, armed;
};

static void changed(void)
{
    FM_FocalHost_redraw();
    FM_FocalHost_inputSound();
}

/* The Q key is still down after the hold: EDIT/SAVE QUICK MENU opens at the focused tile. */
static void hold_expired(void *context)
{
    struct xt3_q_page *q = context;
    if (q->q_key != XT3_Q_KEY_OPENING && q->q_key != XT3_Q_KEY_HOLDING) return;
    /* The opening press can be released before the page first laid out and took its keys. */
    if (q->q_key == XT3_Q_KEY_OPENING && !Focalized_xt3RootQDown()) {
        q->q_key = XT3_Q_KEY_UP;
        return;
    }
    q->q_key = XT3_Q_KEY_TAKEN;
    Focalized_xt3QuickEditState.held_ms = FM_FocalHost_timestampMs() - q->pressed_ms;
    if (!Focalized_xt3QuickEditActive() && Focalized_xt3QuickEditOpen(Focalized_xt3QuickFocus())) {
        Focalized_xt3QuickAssignState.open = 0; /* the page replaces the tile's values */
        changed();
    }
}

static void hold_start(struct xt3_q_page *q, unsigned int pressed_ms)
{
    q->q_key = XT3_Q_KEY_HOLDING;
    q->pressed_ms = pressed_ms;
    Focalized_xt3QuickEditState.held_ms = Focalized_xt3QuickEditState.released_ms = 0;
    Focal_Timer_start(q->hold_id, pressed_ms, Focalized_inputQEditHoldMs, hold_expired, q);
}

static int respond(void *state, uint16_t layer, const struct Focal_Event *event)
{
    struct xt3_q_page *q = state;
    (void)layer;
    if (event->kind == FOCAL_KEY) {
        switch (event->key) {
        case FOCALIZED_KEY_QUICK_MENU:
            if (Focalized_xt3QuickEditActive()) {
                Focal_Timer_cancel(q->hold_id);
                q->q_key = XT3_Q_KEY_TAKEN;
                Focalized_xt3QuickEditClose();
                changed();
            } else {
                hold_start(q, (unsigned int)event->time_ms);
            }
            return 1;
        case FOCALIZED_KEY_QUICK_MENU_RELEASE: {
            /* A short press on Q's tiles closes Q; every other Q release is only taken. */
            const unsigned int was = q->q_key;
            Focalized_xt3QuickEditState.released_ms = (unsigned int)event->time_ms - q->pressed_ms;
            Focal_Timer_cancel(q->hold_id);
            q->q_key = XT3_Q_KEY_UP;
            if (was == XT3_Q_KEY_HOLDING) Focalized_xt3RootClose();
            return 1;
        }
        default:
            return 1;
        }
    }
    if (Focalized_xt3QuickEditActive()) {
        if (Focalized_xt3QuickEditEvent(event)) changed();
        return 1;
    }
    if (Focalized_xt3QuickAssignActive()) {
        switch (event->kind) {
        case FOCAL_BACK:
            Focalized_xt3QuickAssignClose();
            return 1;
        case FOCAL_MOVE:
            Focalized_xt3QuickAssignMove(event->direction == FOCAL_UP || event->direction == FOCAL_LEFT ? -1 : 1);
            return 1;
        case FOCAL_ADJUST:
            Focalized_xt3QuickAssignMove(event->amount < 0 ? -1 : 1);
            return 1;
        case FOCAL_ACTIVATE:
            (void)Focalized_xt3QuickAssignSelect();
            return 1;
        default:
            return 1;
        }
    }
    switch (event->kind) {
    case FOCAL_MOVE:
        Focalized_xt3QuickMove(event->direction == FOCAL_RIGHT ? 1 : event->direction == FOCAL_LEFT ? -1 : 0,
                               event->direction == FOCAL_DOWN ? 1 : event->direction == FOCAL_UP ? -1 : 0);
        changed();
        return 1;
    case FOCAL_ACTIVATE:
        /* STOCK: the focused tile's values, as a tap. X100VI: the changes are already applied, so
         * it closes, as stock. */
        if (!q->shared) {
            (void)Focalized_xt3QuickValuesOpen(Focalized_xt3QuickFocus());
            return 1;
        }
        Focalized_xt3RootClose();
        return 1;
    case FOCAL_BACK:
        Focalized_xt3RootClose();
        return 1;
    case FOCAL_ADJUST:
        /* One step a detent; a step while a frame is in flight is drawn by the frame after it. */
        if (Focalized_xt3QuickStep(event->amount < 0 ? -1 : 1)) changed();
        return 1;
    default:
        return 1;
    }
}

/* After each frame, stock change or settings change. The opening press's hold starts once its timer
 * is laid out (a timer starts only from a pass after the one that declared it). In the X100VI look the
 * tiles that changed are read into the page and its value strip steps on toward the value a drag
 * settled on. */
static int work(void *state)
{
    struct xt3_q_page *q = state;
    if (!q->working) return 0;
    if (q->q_key == XT3_Q_KEY_OPENING && !q->armed) {
        Focal_Timer_start(q->hold_id, q->opened_ms, Focalized_inputQEditHoldMs, hold_expired, q);
        q->armed = 1;
    }
    if (q->shared && Focalized_xt3QContentSample(!Focalized_xt3QuickEditActive())) Focal_relayout(q);
    q->working = q->shared;
    return q->working;
}

static void cleanup(void *state)
{
    struct xt3_q_page *q = state;
    q->working = 0;
    Focal_Timer_cancel(q->hold_id);
    Focalized_QViewReset();
}

/* A new opening of Q. The record can outlive an opening (the warm-up's, then a press's): its timer
 * and its sampling start again for this one. */
static void open_q(struct xt3_q_page *q, const struct Focalized_Xt3QPageProps *props)
{
    if (q->hold_id) Focal_Timer_cancel(q->hold_id);
    q->serial = props->serial;
    q->opened_ms = props->opened_ms;
    q->hold_id = FOCAL_ID("hold").id;
    q->q_key = XT3_Q_KEY_UP;
    q->shared = Focalized_xt3StyleGet() != FOCALIZED_XT3_STYLE_STOCK;
    q->pressed_ms = props->opened_ms;
    q->armed = 0;
    if (props->pressed) {
        q->q_key = XT3_Q_KEY_OPENING;
        Focalized_xt3QuickEditState.held_ms = Focalized_xt3QuickEditState.released_ms = 0;
    }
    Focal_focus(0, 0);
    Focal_onCleanup(q, cleanup);
    if ((q->shared || props->pressed) && !q->working) {
        q->working = 1;
        Focal_work(q, FM_FOCAL_CHANGE_FRAME | FM_FOCAL_CHANGE_STOCK | FM_FOCAL_CHANGE_SETTINGS,
                   work);
    } else if (!q->shared && !props->pressed) {
        q->working = 0;
    }
}

void Focalized_xt3QPage(const struct Focalized_Xt3QPageProps *props)
{
    FOCAL_COMPONENT(Focalized_Xt3QPage) {
        struct xt3_q_page *q = FOCAL_STATE(struct xt3_q_page);
        const struct Focalized_QContent *content = Focalized_xt3QContent();
        if (!q) continue;
        if (q->serial != props->serial || !q->hold_id) open_q(q, props);
        Focal_ownRoot(respond, q);
        /* Declared on both pages: the press that opens EDIT/SAVE QUICK MENU still ends here. */
        Focal_Timer((Clay_ElementId){.id = q->hold_id});
        if (Focalized_xt3QuickEditActive()) {
            Focalized_xt3QuickEditScreen();
            /* The page's keys move its own cursor (Focalized_xt3QuickEditEvent): they reach the root. */
            Focal_focus(0, 0);
        }
        else if (!q->shared) Focalized_xt3QuickStockScreen();
        else if (content) Focalized_QView(content);
    }
}
