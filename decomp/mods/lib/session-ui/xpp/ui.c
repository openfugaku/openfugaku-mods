/* lib/session-ui on the X-Processor Pro (first target x100f-212): the X70 library's UI-task
 * mailbox (include/session_ui.h, README.md "UI request mailbox") over lib/menu's
 * x70_menu_post instead of the X70's OSAL receive/poll overrides. README.md, "X-Processor Pro body".
 *
 * The X70 body overrides the stock OSAL receive and poll entries and waits for stock's UI hold
 * (frame_policy + 0x605c) after a settings publication. This body installs no hook of its
 * own: a request is one x70_menu_post callback, which lib/menu's ui_next_event hook runs on
 * the native `ui` task between two events (lib/menu/xpp/README.md "Posting to the UI task").
 * No X-Processor Pro counterpart of the X70 hold or of its settings publication is known,
 * so a request completes when its operation returns.
 *
 * Ops on this body:
 *   SESSION_UI_SET      the stock apply past lib/menu's hooks, setp_apply_row(setting, code):
 *                       `setting` is the stock setting code (menu table property, e.g. x100f-212
 *                       HIGHLIGHT TONE 0x1ef) and `code` its row key (the menu's domain), not
 *                       the X70's ui_apply_setting option code. Only in REC, PLAY and the set-up
 *                       modes (ui_mode 3..6, where stock's own menu applies run); else -1.
 *   SESSION_UI_BATCH    the registered handler(setting, code), as on the X70.
 *   SESSION_UI_PUBLISH, SESSION_IMAGE_APPLY: -38 (no counterpart here), nothing changed.
 * The mailbox layout, sequencing and the zero return of every submit entry are the X70's.
 */
#include "x70mod.h"
#include "x70_menu.h"
#include "fm_hook.h"
#include "session_ui.h"

extern volatile unsigned char ui_mode;
void setp_apply_row_hook_stock(void);   /* lib/menu's FM_HOOK_ENTRY_ARGS: stock code past the hook */
typedef unsigned int setp_apply_row_fn(unsigned int, unsigned int);
enum { MODE_REC = 3, MODE_SETUP_PLAY = 6, NOT_SUPPORTED = -38, WRONG_MODE = -1 };

X70_SHARED struct session_ui_request session_ui_mailbox;
X70_SHARED static int (*batch_handler)(unsigned int, unsigned int);
/* A coalesced batch posted again while it runs: run once more instead of completing. */
X70_SHARED static unsigned int batch_again;

static void complete(void)
{
    session_ui_mailbox.phase = SESSION_UI_DONE;
    __asm__ volatile("dmb" ::: "memory");
    session_ui_mailbox.completed = session_ui_mailbox.requested;
}

static void execute(void);

/* Queue the request's run on the `ui` task; a refused post completes it with its status. */
static void dispatch(void)
{
    int status = x70_menu_post(execute);
    if (status) {
        session_ui_mailbox.enqueue_status = (unsigned int)status;
        session_ui_mailbox.status = status;
        complete();
    }
}

/* On the `ui` task, from lib/menu's ui_next_event hook. */
static void execute(void)
{
    unsigned int mode = ui_mode;
    ++session_ui_mailbox.dispatches;
    session_ui_mailbox.phase = SESSION_UI_RUNNING;
    switch (session_ui_mailbox.op) {
    case SESSION_UI_SET:
        if (mode < MODE_REC || mode > MODE_SETUP_PLAY) { session_ui_mailbox.status = WRONG_MODE; break; }
        FM_ENTRY_ARGS_STOCK(setp_apply_row_hook, setp_apply_row_fn)(session_ui_mailbox.setting, session_ui_mailbox.code);
        session_ui_mailbox.status = 0;
        break;
    case SESSION_UI_BATCH:
        session_ui_mailbox.status = batch_handler ?
            batch_handler(session_ui_mailbox.setting, session_ui_mailbox.code) : NOT_SUPPORTED;
        break;
    default:
        session_ui_mailbox.status = NOT_SUPPORTED;
        break;
    }
    if (session_ui_mailbox.op == SESSION_UI_BATCH && batch_again) {
        batch_again = 0;
        session_ui_mailbox.phase = SESSION_UI_QUEUED;
        dispatch();
        return;
    }
    complete();
}

unsigned int session_ui_submit(unsigned int op, unsigned int setting, unsigned int code)
{
    unsigned int sequence;
    if (session_ui_mailbox.requested != session_ui_mailbox.completed) {
        session_ui_mailbox.enqueue_sequence = session_ui_mailbox.requested;
        session_ui_mailbox.enqueue_status = 1;
        return 0;
    }
    sequence = session_ui_mailbox.requested + 1;
    if (!sequence) sequence = 1;
    session_ui_mailbox.op = op;
    session_ui_mailbox.setting = setting;
    session_ui_mailbox.code = code;
    session_ui_mailbox.status = 0;
    session_ui_mailbox.phase = SESSION_UI_QUEUED;
    session_ui_mailbox.task = 0;    /* the `ui` task; this body reads no task ID */
    session_ui_mailbox.enqueue_sequence = sequence;
    session_ui_mailbox.enqueue_status = 0;
    __asm__ volatile("dmb" ::: "memory");
    session_ui_mailbox.requested = sequence;
    dispatch();
    return 0;   /* as on the X70: read enqueue_status and the sequenced completion */
}

unsigned int session_ui_post_batch(int (*handler)(unsigned int, unsigned int), unsigned int setting,
                                   unsigned int code)
{
    if (session_ui_mailbox.requested == session_ui_mailbox.completed) batch_handler = handler;
    return session_ui_submit(SESSION_UI_BATCH, setting, code);
}

/* `ui` task callers only (the X70 contract). While the same handler is outstanding, accept
 * without a second request: a run still queued reads the caller's latest state, and a call
 * made while it runs (from the handler itself) runs it once more after it returns. */
unsigned int session_ui_post_batch_coalesced(int (*handler)(unsigned int, unsigned int))
{
    if (session_ui_mailbox.requested != session_ui_mailbox.completed &&
        session_ui_mailbox.op == SESSION_UI_BATCH && batch_handler == handler) {
        if (session_ui_mailbox.phase != SESSION_UI_QUEUED) batch_again = 1;
        session_ui_mailbox.enqueue_sequence = session_ui_mailbox.requested;
        session_ui_mailbox.enqueue_status = 0;
        return 0;
    }
    return session_ui_post_batch(handler, 0, 0);
}
