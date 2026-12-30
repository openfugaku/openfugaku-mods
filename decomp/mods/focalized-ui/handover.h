#ifndef FOCALIZED_HANDOVER_H
#define FOCALIZED_HANDOVER_H

/* The handover between Focal's apps and stock (session_handover.c): one
 * checked state machine for who owns the screen, the input and the display.
 * Pure: no firmware and no storage. The session (session.c) keeps the state;
 * Focalized_sessionGo is its only transition, and it asks this machine for
 * every step. */

/* The session's phase. Tools read the phase word (Focalized_sessionPhase)
 * by these values. */
enum Focalized_SessionState {
    /* Stock owns the display; the warm app may be mounted. */
    FOCALIZED_SESSION_CLOSED,
    /* The app opens over stock's menu or Q: after MENU it already shows and
     * takes keys while stock's menu opens underneath. */
    FOCALIZED_SESSION_OPENING,
    /* The app owns the display and its keys. */
    FOCALIZED_SESSION_OPEN,
    /* The user switched a row to its stock screen: the driver positions
     * stock's menu, opens the row, and stock shows it until it returns. */
    FOCALIZED_SESSION_HANDING_OFF,
    /* Stock is back at its menu: its cursor is restored and GL shows again. */
    FOCALIZED_SESSION_RETURNING,
    /* GL retires; stock's menu closes unless stock keeps it. */
    FOCALIZED_SESSION_CLOSING,
    FOCALIZED_SESSION_PHASES,
};

/* Why the session moves. Each handover path names its cause; the machine
 * says where it leads from the phase the session is in. */
enum Focalized_HandoverCause {
    /* MENU, Q or a route over the shooting display: the app takes the
     * screen and the keys at once. */
    FOCALIZED_HANDOVER_ENTRY_KEY,
    /* Over stock's own context (stock's Q or menu, a style switch, a
     * reinstall): stock keeps the keys until the app shows. */
    FOCALIZED_HANDOVER_ENTRY_STOCK,
    /* The app's frame is on the panel. */
    FOCALIZED_HANDOVER_SHOWN,
    /* Stock's context went before the app showed: nothing was taken. */
    FOCALIZED_HANDOVER_ABANDONED,
    /* A row opens one of stock's screens. */
    FOCALIZED_HANDOVER_TO_STOCK_SCREEN,
    /* Stock's screen returned to its menu. */
    FOCALIZED_HANDOVER_STOCK_RETURNED,
    /* The app, the user or stock ends the session. Once CLOSING, a further
     * close enters CLOSING again for what it decides (its frame, stock's
     * side) but keeps CLOSING's first deadline. */
    FOCALIZED_HANDOVER_CLOSE,
    /* A failure or the runtime's teardown: also from CLOSED, to close a
     * stock menu still open beneath; absorbed once CLOSING. */
    FOCALIZED_HANDOVER_RECOVER,
    /* Stock owns the screen, the input and the display again. */
    FOCALIZED_HANDOVER_RELEASED,
    FOCALIZED_HANDOVER_CAUSES,
};

/* The cause leaves the session in its phase. */
#define FOCALIZED_HANDOVER_STAY (-1)
/* The machine does not allow the cause in that phase. */
#define FOCALIZED_HANDOVER_ILLEGAL (-2)

/* The next phase, FOCALIZED_HANDOVER_STAY or FOCALIZED_HANDOVER_ILLEGAL. */
int Focalized_handoverNext(enum Focalized_SessionState from, enum Focalized_HandoverCause cause);

enum Focalized_Owner {
    FOCALIZED_OWNER_STOCK,
    FOCALIZED_OWNER_FOCAL,
};

/* Who owns each of the three in a phase. The screen is whose controller the
 * user is in; the input is who decides a key first (runtime_app.c); the
 * display is whose frames stand on the panel and whose menu scenes Focal
 * claims from stock (Focalized_sessionClaims). */
struct Focalized_Owners {
    unsigned char screen, input, display; /* enum Focalized_Owner */
};

/* The facts within a phase that the owners depend on. */
struct Focalized_HandoverFacts {
    /* OPENING was started by a key or route (ENTRY_KEY), not by stock. */
    unsigned char key_entry;
    /* CLOSING keeps the app's last frame until stock has left its menu. */
    unsigned char frame_retained;
    /* HANDING_OFF or RETURNING with stock's Q or menu as the screen: Focal
     * keeps those scenes so stock's own menu frame never shows. */
    unsigned char stock_menu_beneath;
};

struct Focalized_Owners Focalized_handoverOwners(enum Focalized_SessionState phase,
                                                 struct Focalized_HandoverFacts facts);

/* The status word tools read: phase in bits 0..7, the last cause in 8..15,
 * screen, input and display owners in bits 16, 17 and 18. */
unsigned int Focalized_handoverStatusWord(enum Focalized_SessionState phase,
                                          enum Focalized_HandoverCause cause,
                                          struct Focalized_Owners owners);

#endif
