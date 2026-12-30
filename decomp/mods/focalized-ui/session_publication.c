/* The session's part of the frame step while the app is open: follow
 * stock's controller before the host lays the app out. */
#include "session_internal.h"
#include "session_platform.h"
#include "fm_focal_host.h"
#include "focal_ui.h"

/* xt20_root.c; absent on the other bodies, which keep the plain step. */
extern int FM_XppFocal_hidden(void) __attribute__((weak));

enum FM_FocalStep Focalized_sessionPrepareFrame(void)
{
    /* An app over a native controller (Q) follows it; an app on stock's own
     * screen closes when stock leaves that screen. */
    enum Focalized_AppStatus status = Focalized_sessionAppStatus();
    (void)Focalized_sessionStockFollowRoot(1);
    if (status == FOCALIZED_APP_CLOSE || Focalized_sessionStockLeft()) {
        Focalized_sessionStockHoldSelection();
        Focalized_sessionGo(FOCALIZED_HANDOVER_CLOSE);
        return FM_FOCAL_IDLE;
    }
    if (status == FOCALIZED_APP_WAIT) {
        FM_FocalHost_schedule();
        return FM_FOCAL_IDLE;
    }
    /* An open page takes the display back: after a standby it opens again
     * hidden, and on the X-T20 a view-mode switch hides it for a few frames
     * while stock's window closes. */
    if (READ(Focalized_sessionPhase) == FOCALIZED_SESSION_OPEN &&
        (!FM_XppFocal_hidden || !FM_XppFocal_hidden()) &&
        FM_FocalHost_displayState() == FM_FOCAL_DISPLAY_RUNNING &&
        FM_FocalHost_displayHidden()) {
        const int result = FM_FocalHost_show();
        if (result < 0) {
            FM_FocalHost_fail(result);
            return FM_FOCAL_IDLE;
        }
        if (result > 0) FM_FocalHost_schedule();
        /* A show drops what was drawn while hidden, and the change of output
         * may already have been drawn: this frame is laid out and drawn afresh. */
        else FM_FocalHost_redraw();
    }
    return FM_FOCAL_LAYOUT;
}

void Focalized_sessionRedraw(void)
{
    if (FM_FocalHost_failed()) return;
    if (!Focalized_sessionAppOpen() && READ(Focalized_sessionPhase) != FOCALIZED_SESSION_CLOSED) return;
    FM_FocalHost_changed();
}
