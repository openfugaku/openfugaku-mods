/* Live Q presentation over the native Q controller and transaction. The page
 * itself is shared (q_menu_view.c); this is the X70's session around it: its
 * keys, the assignment page and its stock state. */
#include "stock_screen.h"
#include "target_facts.generated.h"
#include "focal_components.h"
#include "q_menu.h"
#include "q_menu_view.h"
#include "q_assignment.h"
#include "q_observation.h"
#include "direct_actions.h"
#include "../lib/resources/qfn-stock/stock_actions.h"
#include "focal_timer.h"
#include "app.h"
#include "input_profile.h"
#include "session_internal.h"
#include "fm_log.h"
#include "session_platform.h"
#include "x70_menu.h"
#include "x70_icons.h"
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* The Q key's press, as Q's root decided it: a short press closes Q, a
 * hold pushes the assignment page, and a press on the page pops it. */
enum q_key {
    Q_KEY_UP,
    Q_KEY_ENTERING, /* the opening press may enter assignment, never close Q */
    Q_KEY_HOLDING,  /* pressed on Q's tiles: the hold timer runs */
    Q_KEY_TAKEN,    /* the rest of this press does nothing */
};

struct q_view {
    const struct Focalized_AppDelegate *delegate;
    struct Focalized_MenuModel model;
    enum Focalized_AppStatus status;
    unsigned int sampled_revision;
    unsigned char initialized;
    unsigned char direct;
    double opened_ms;
    uint32_t hold_id;
    struct Focalized_QContent content;
    enum q_key q_key;
    /* EDIT/SAVE QUICK MENU, pushed over Q's tiles. */
    struct Focalized_QAssignment assignment;
    unsigned char closing;
    /* Q has shown its tiles this opening: while stock applies a value it
     * reports Q opening again, and the tiles stay as they were. */
    unsigned char shown;
};

#if FOCALIZED_OBSERVE_APP
X70_SHARED volatile enum Focalized_QPage Focalized_observedQPage;
X70_SHARED volatile unsigned int Focalized_observedQFocus;
X70_SHARED volatile unsigned int Focalized_observedQChoice;
X70_SHARED volatile unsigned int Focalized_observedQTile;
X70_SHARED volatile unsigned int Focalized_observedQChoiceKeys[Q_OBSERVED_CHOICES];
X70_SHARED volatile unsigned int Focalized_observedQChoiceCount;
static void observe_q(void *state)
{
    static const struct Focalized_QObservation words = {
        &Focalized_observedQPage, &Focalized_observedQFocus, &Focalized_observedQChoice,
        &Focalized_observedQTile, Focalized_observedQChoiceKeys, &Focalized_observedQChoiceCount,
    };
    const struct q_view *q = state;
    Focalized_QObservation_publish(&words, &q->assignment, q->content.focused);
}
#endif

static int q_respond(void *, uint16_t, const struct Focal_Event *);
static void hold_expired(void *);

static void screen(const void *props)
{
    struct q_view *q = (void *)props;
    Focal_ownRoot(q_respond, q);
    /* Declared on both pages: the press that pushes the page still ends here. */
    Focal_Timer((Clay_ElementId){.id = q->hold_id});
    if (q->direct && q->q_key == Q_KEY_ENTERING)
        Focal_Timer_start(q->hold_id, q->opened_ms, Focalized_inputQEditHoldMs, hold_expired, q);
    if (q->assignment.page != FOCALIZED_Q_PAGE_ROOT) {
        FOCALIZED_Q_ASSIGNMENT(.page = &q->assignment);
        return;
    }
    if (q->status == FOCALIZED_APP_OPEN) q->shown = 1;
    else if (q->status != FOCALIZED_APP_WAIT || !q->shown) return;
    Focalized_QView(&q->content);
}

static int open_q(struct q_view *q)
{
    if (Focalized_menuOpenEmpty(&q->model)) return 0;
    Focal_focus(0, 0);
    Focalized_QViewReset();
    q->shown = 0;
    q->assignment.model = &q->model;
    q->status = FOCALIZED_APP_WAIT;
    return 1;
}

/* The hold pushes the assignment page inside Q; stock's Q stays live under it
 * and never sees the press. */
static void hold_expired(void *context)
{
    struct q_view *q = context;
    if (q->q_key == Q_KEY_ENTERING && !Focalized_inputQHeld()) {
        q->q_key = Q_KEY_UP;
        return;
    }
    q->q_key = Q_KEY_TAKEN;
    (void)Focalized_QAssignment_push(&q->assignment, q->content.focused);
    Focalized_sessionRedraw();
}

static void close_direct_q(struct q_view *q, int accept, enum Focalized_AppExit reason)
{
    Focal_Timer_cancel(q->hold_id);
    Focalized_QAssignment_pop(&q->assignment);
    Focalized_qSessionEnd(accept);
    if (q->delegate && q->delegate->exit) q->delegate->exit(reason, 0);
}

static unsigned int adjacent_tile(unsigned int tile, enum Focal_Direction direction)
{
    if (direction == FOCAL_UP) return (tile + 12u) % 16u;
    if (direction == FOCAL_DOWN) return (tile + 4u) % 16u;
    return (tile & ~3u) | ((tile + (direction == FOCAL_LEFT ? 3u : 1u)) & 3u);
}

static int q_respond(void *state, uint16_t layer,
                      const struct Focal_Event *event)
{
    struct q_view *q = state;
    (void)layer;
    if (event->kind == FOCAL_KEY) {
        switch (event->key) {
        case FOCALIZED_KEY_CAPTURE:
        case FOCALIZED_KEY_PLAYBACK:
            if (q->direct) {
                close_direct_q(q, 1, event->key == FOCALIZED_KEY_PLAYBACK ?
                    FOCALIZED_APP_EXIT_PLAYBACK : FOCALIZED_APP_EXIT_STOCK_CLOSES);
                return 0;
            }
            Focal_Timer_cancel(q->hold_id);
            break;
        case FOCALIZED_KEY_QUICK_MENU:
            if (q->assignment.page != FOCALIZED_Q_PAGE_ROOT) {
                Focalized_QAssignment_pop(&q->assignment);
                q->q_key = Q_KEY_TAKEN;
            } else {
                Focal_Timer_start(q->hold_id, event->time_ms,
                                   Focalized_inputQEditHoldMs, hold_expired, q);
                q->q_key = Q_KEY_HOLDING;
            }
            Focalized_sessionRedraw();
            return 1;
        case FOCALIZED_KEY_QUICK_MENU_RELEASE:
            if (q->q_key == Q_KEY_ENTERING) {
                Focal_Timer_cancel(q->hold_id);
            } else if (q->q_key == Q_KEY_HOLDING) {
                Focal_Timer_cancel(q->hold_id);
                if (q->direct) close_direct_q(q, 1, FOCALIZED_APP_EXIT_DISMISS);
                else (void)Focalized_directQClose();
            }
            q->q_key = Q_KEY_UP;
            return 1;
        }
    }
    if (Focalized_QAssignment_respond(&q->assignment, event)) return 1;
    if (q->direct) {
        switch (event->kind) {
        case FOCAL_MOVE:
            Focalized_qFocus(adjacent_tile(q->content.focused, event->direction));
            Focalized_sessionRedraw();
            return 1;
        case FOCAL_ADJUST:
            for (int step = event->amount; step; step -= step > 0 ? 1 : -1)
                if (!Focalized_qAdjust(step)) break;
            Focalized_sessionRedraw();
            return 1;
        case FOCAL_ACTIVATE:
        case FOCAL_BACK:
            close_direct_q(q, event->kind == FOCAL_ACTIVATE, FOCALIZED_APP_EXIT_DISMISS);
            return 1;
        default:
            return 0;
        }
    }
    (void)x70_menu_post(Focalized_sessionRedraw);
    return 0;
}

static enum Focalized_AppStatus stock_status(struct Focalized_StockState *state)
{
    Focalized_stockClassify(state);
    if (state->screen == FOCALIZED_STOCK_Q_OPENING) return FOCALIZED_APP_WAIT;
    if (state->screen == FOCALIZED_STOCK_Q) return FOCALIZED_APP_OPEN;
    return FOCALIZED_APP_CLOSE;
}

static int read_q(struct q_view *q)
{
    unsigned int focused = q->content.focused;
    Focalized_qRead(&q->content);
    int changed = focused != q->content.focused;
    /* A long Q press opened Q from the shooting display. Once stock
     * holds its cursor, that press starts the assignment at its tile. */
    if (!q->direct && q->q_key == Q_KEY_UP && q->assignment.page == FOCALIZED_Q_PAGE_ROOT &&
        Focalized_inputQHeld()) {
        q->q_key = Q_KEY_TAKEN;
        changed |= Focalized_QAssignment_push(&q->assignment, q->content.focused);
    }
    /* A dial step scrolls the focused tile's value strip to the next value
     * (the strip moves as a layer). With MENU ANIMATIONS OFF the value
     * changes at once, and only a touch screen keeps the strip for a pan. */
    enum Focalized_QStripMode mode = FOCALIZED_Q_STATIC;
    if (q->assignment.page == FOCALIZED_Q_PAGE_ROOT &&
        (FOCALIZED_TOUCH_PANEL || !(Focal_accessibility() & FOCAL_REDUCED_MOTION)))
        mode = FOCALIZED_Q_STRIP;
    Focalized_QViewSample(&q->content, mode);
    return changed;
}

static int sample_q(void *state)
{
    struct q_view *q = state;
    struct Focalized_StockState stock;
    const enum Focalized_AppStatus status = q->direct ?
        (Focalized_qSessionActive() ? FOCALIZED_APP_OPEN : FOCALIZED_APP_CLOSE) : stock_status(&stock);
    const unsigned int revision = FM_FocalHost_contentRevision();
    int changed = status != q->status;
    /* Why Q gave stock's screen back: what stock showed at that moment. */
    if (!q->direct && status == FOCALIZED_APP_CLOSE && q->status != FOCALIZED_APP_CLOSE) {
        FM_LOG_TEXT("FUI Q closed", stock.screen | (unsigned int)stock.mode << 8 |
            (unsigned int)stock.root << 16 | (unsigned int)stock.depth << 24);
        FM_LOG_TEXT("FUI Q closed scene", stock.identity);
    }
    q->status = status;
    if (status == FOCALIZED_APP_OPEN &&
        (q->direct || changed || revision != q->sampled_revision || Focalized_QViewDriving())) {
        changed |= revision != q->sampled_revision;
        changed |= read_q(q);
    }
    if (q->delegate && q->delegate->status) q->delegate->status(status);
    if (changed) Focal_relayout(q);
    q->sampled_revision = FM_FocalHost_contentRevision();
    return status != FOCALIZED_APP_CLOSE;
}

static void q_cleanup(void *state)
{
    struct q_view *q = state;
    if (q->closing) return;
    q->closing = 1;
    Focal_Timer_cancel(q->hold_id);
    Focalized_QAssignment_pop(&q->assignment);
    if (q->direct) Focalized_qSessionEnd(0);
}

void Focalized_QApp(struct Focalized_QAppProps props)
{
    FOCAL_COMPONENT(Focalized_QApp) {
        struct q_view *q = FOCAL_STATE(struct q_view);
        if (q) {
            q->delegate = props.delegate;
            if (!q->initialized) {
                if (!open_q(q)) {
                    Focalized_qSessionEnd(0);
                    if (props.delegate && props.delegate->failed)
                        props.delegate->failed(FOCALIZED_SESSION_ERROR_VIEW_OPEN);
                    continue;
                }
                q->direct = Focalized_qSessionActive();
                /* Direct Q already owns its values. Draw the grid in the first
                 * layout so the renderer waits for its opening artwork. */
                if (q->direct) {
                    q->status = FOCALIZED_APP_OPEN;
                    read_q(q);
                }
                if (q->direct && Focalized_inputQHeld()) {
                    q->q_key = Q_KEY_ENTERING;
                    /* The runtime's clock: a toolkit made again after a failure
                     * has no frame time yet (kit 152d: 0, and the hold fired at once). */
                    q->opened_ms = FM_FocalHost_timestampMs();
                }
                q->initialized = 1;
                q->hold_id = FOCAL_ID("hold").id;
                Focal_onCleanup(q, q_cleanup);
                Focal_work(q, FM_FOCAL_CHANGE_FRAME | FM_FOCAL_CHANGE_STOCK |
                    FM_FOCAL_CHANGE_SETTINGS, sample_q);
#if FOCALIZED_OBSERVE_APP
                Focal_observe(q, FOCAL_OBSERVE_SUMMARY, observe_q);
#endif
            }
            screen(q);
        }
    }
}
