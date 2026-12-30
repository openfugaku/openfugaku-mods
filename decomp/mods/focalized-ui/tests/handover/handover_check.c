/* The handover machine (handover.h): its whole table, the order in which the
 * screen, the input and the display change owner, that every phase finds its
 * way back to CLOSED, and the sequences of two release findings: MENU after
 * a switch between the LCD and the viewfinder and leaving
 * playback quickly on the X-E2S. */
#include "handover.h"
#include <assert.h>
#include <stdio.h>

enum { CLOSED = FOCALIZED_SESSION_CLOSED, OPENING = FOCALIZED_SESSION_OPENING,
       OPEN = FOCALIZED_SESSION_OPEN, HANDING_OFF = FOCALIZED_SESSION_HANDING_OFF,
       RETURNING = FOCALIZED_SESSION_RETURNING, CLOSING = FOCALIZED_SESSION_CLOSING,
       STAY = FOCALIZED_HANDOVER_STAY, ILLEGAL = FOCALIZED_HANDOVER_ILLEGAL };

#define PHASES FOCALIZED_SESSION_PHASES
#define CAUSES FOCALIZED_HANDOVER_CAUSES

/* The table, written out once more: every phase answers every cause. */
static const int expected[PHASES][CAUSES] = {
    /*            ENTRY_KEY ENTRY_STOCK SHOWN    ABANDONED TO_STOCK     STOCK_RET  CLOSE    RECOVER  RELEASED */
    [CLOSED]    = {OPENING, OPENING,  ILLEGAL, ILLEGAL, ILLEGAL,     ILLEGAL,   ILLEGAL, CLOSING, ILLEGAL},
    [OPENING]   = {ILLEGAL, ILLEGAL,  OPEN,    CLOSED,  HANDING_OFF, ILLEGAL,   CLOSING, CLOSING, ILLEGAL},
    [OPEN]      = {ILLEGAL, ILLEGAL,  ILLEGAL, ILLEGAL, HANDING_OFF, ILLEGAL,   CLOSING, CLOSING, ILLEGAL},
    [HANDING_OFF] = {ILLEGAL, ILLEGAL, ILLEGAL, ILLEGAL, ILLEGAL,    RETURNING, CLOSING, CLOSING, ILLEGAL},
    [RETURNING] = {ILLEGAL, ILLEGAL,  OPEN,    ILLEGAL, ILLEGAL,     ILLEGAL,   CLOSING, CLOSING, ILLEGAL},
    [CLOSING]   = {ILLEGAL, ILLEGAL,  ILLEGAL, ILLEGAL, ILLEGAL,     ILLEGAL,   CLOSING, STAY,    CLOSED},
};

static int phase;

static void go(enum Focalized_HandoverCause cause)
{
    const int next = Focalized_handoverNext((enum Focalized_SessionState)phase, cause);
    assert(next != ILLEGAL);
    if (next != STAY) phase = next;
}

static void check_table(void)
{
    for (int from = 0; from < PHASES; ++from)
        for (int cause = 0; cause < CAUSES; ++cause)
            assert(Focalized_handoverNext((enum Focalized_SessionState)from,
                                          (enum Focalized_HandoverCause)cause) == expected[from][cause]);
    /* Out of range is refused, never read past the table. */
    assert(Focalized_handoverNext(PHASES, FOCALIZED_HANDOVER_CLOSE) == ILLEGAL);
    assert(Focalized_handoverNext(CLOSED, CAUSES) == ILLEGAL);
    assert(Focalized_handoverNext((enum Focalized_SessionState)-1, FOCALIZED_HANDOVER_CLOSE) == ILLEGAL);
}

/* The illegal handovers that would hand ownership over out of order. */
static void check_illegal(void)
{
    /* Nothing shows without an opening, and an open app does not open again. */
    assert(Focalized_handoverNext(CLOSED, FOCALIZED_HANDOVER_SHOWN) == ILLEGAL);
    assert(Focalized_handoverNext(OPEN, FOCALIZED_HANDOVER_SHOWN) == ILLEGAL);
    assert(Focalized_handoverNext(OPEN, FOCALIZED_HANDOVER_ENTRY_KEY) == ILLEGAL);
    assert(Focalized_handoverNext(OPENING, FOCALIZED_HANDOVER_ENTRY_STOCK) == ILLEGAL);
    /* A closing app does not show again or open over stock: MENU waits for CLOSED. */
    assert(Focalized_handoverNext(CLOSING, FOCALIZED_HANDOVER_SHOWN) == ILLEGAL);
    assert(Focalized_handoverNext(CLOSING, FOCALIZED_HANDOVER_ENTRY_KEY) == ILLEGAL);
    assert(Focalized_handoverNext(CLOSING, FOCALIZED_HANDOVER_TO_STOCK_SCREEN) == ILLEGAL);
    /* Only CLOSING gives everything back to stock. */
    for (int from = 0; from < PHASES; ++from)
        if (from != CLOSING)
            assert(Focalized_handoverNext((enum Focalized_SessionState)from,
                                          FOCALIZED_HANDOVER_RELEASED) == ILLEGAL);
    /* A handoff's return only follows a handoff. */
    assert(Focalized_handoverNext(OPEN, FOCALIZED_HANDOVER_STOCK_RETURNED) == ILLEGAL);
    /* Nothing to close while closed; a teardown or failure still may. */
    assert(Focalized_handoverNext(CLOSED, FOCALIZED_HANDOVER_CLOSE) == ILLEGAL);
    assert(Focalized_handoverNext(CLOSED, FOCALIZED_HANDOVER_RECOVER) == CLOSING);
}

/* Ownership nests: Focal takes the display, then the screen, then the input,
 * and gives them back in the reverse order. In no phase does Focal own the
 * input without the screen, or the screen without the display. */
static void check_order(void)
{
    for (int p = 0; p < PHASES; ++p)
        for (unsigned int bits = 0; bits < 8; ++bits) {
            const struct Focalized_HandoverFacts facts = {
                .key_entry = bits & 1, .frame_retained = bits >> 1 & 1,
                .stock_menu_beneath = bits >> 2 & 1};
            const struct Focalized_Owners o =
                Focalized_handoverOwners((enum Focalized_SessionState)p, facts);
            if (o.input == FOCALIZED_OWNER_FOCAL) assert(o.screen == FOCALIZED_OWNER_FOCAL);
            if (o.screen == FOCALIZED_OWNER_FOCAL) assert(o.display == FOCALIZED_OWNER_FOCAL);
        }
    const struct Focalized_HandoverFacts none = {0}, key = {.key_entry = 1},
        retained = {.frame_retained = 1}, beneath = {.stock_menu_beneath = 1};
    struct Focalized_Owners o = Focalized_handoverOwners(CLOSED, none);
    assert(!o.screen && !o.input && !o.display);
    o = Focalized_handoverOwners(OPEN, none);
    assert(o.screen && o.input && o.display);
    /* After MENU the app takes all three at once; over stock's context stock keeps them. */
    o = Focalized_handoverOwners(OPENING, key);
    assert(o.screen && o.input && o.display);
    o = Focalized_handoverOwners(OPENING, none);
    assert(!o.screen && !o.input && !o.display);
    /* Closing: the keys and the screen are stock's at once; a retained frame
     * is the last thing Focal gives back. */
    o = Focalized_handoverOwners(CLOSING, retained);
    assert(!o.screen && !o.input && o.display);
    o = Focalized_handoverOwners(CLOSING, none);
    assert(!o.screen && !o.input && !o.display);
    /* Handing off over stock's menu keeps its scenes from stock's own frame. */
    o = Focalized_handoverOwners(HANDING_OFF, beneath);
    assert(!o.input && o.display);
    o = Focalized_handoverOwners(RETURNING, none);
    assert(!o.input && !o.display);
    assert(Focalized_handoverStatusWord(CLOSING, FOCALIZED_HANDOVER_CLOSE,
        Focalized_handoverOwners(CLOSING, retained)) ==
        (CLOSING | FOCALIZED_HANDOVER_CLOSE << 8 | 1u << 18));
}

/* No trap: every phase reaches CLOSED, and every phase but CLOSED gets
 * there by RECOVER and RELEASED, whatever went wrong. Every phase is
 * reachable from CLOSED. */
static void check_reachability(void)
{
    int reached[PHASES] = {[CLOSED] = 1}, grew = 1;
    while (grew) {
        grew = 0;
        for (int p = 0; p < PHASES; ++p) {
            if (!reached[p]) continue;
            for (int c = 0; c < CAUSES; ++c) {
                const int next = expected[p][c];
                if (next >= 0 && !reached[next]) reached[next] = grew = 1;
            }
        }
    }
    for (int p = 0; p < PHASES; ++p) assert(reached[p]);
    for (int p = 0; p < PHASES; ++p) {
        if (p == CLOSED) continue;
        phase = p;
        go(FOCALIZED_HANDOVER_RECOVER);
        assert(phase == CLOSING);
        go(FOCALIZED_HANDOVER_RELEASED);
        assert(phase == CLOSED);
    }
}

/* P0-5b (#3505): a MENU pressed while stock switches between the LCD and
 * the viewfinder. The key filter drops it while the old output is off and
 * the new one not yet on (output_hold_check.c), with no handover: the
 * session stays CLOSED and stock owns all three. The next MENU opens. A MENU
 * that was taken is never lost silently: it either shows (SHOWN) or the
 * opening fails (OPEN_TIMEOUT, or the runtime failure #3505 fixed), and
 * RECOVER hands everything back. */
static void check_output_switch_menu(void)
{
    phase = CLOSED;
    /* The dropped MENU: no cause reaches the machine. */
    struct Focalized_Owners o = Focalized_handoverOwners(CLOSED, (struct Focalized_HandoverFacts){0});
    assert(!o.input && !o.display);
    /* The switch is done: MENU opens on the new output. */
    go(FOCALIZED_HANDOVER_ENTRY_KEY);
    assert(phase == OPENING);
    o = Focalized_handoverOwners(OPENING, (struct Focalized_HandoverFacts){.key_entry = 1});
    assert(o.input && o.display);
    go(FOCALIZED_HANDOVER_SHOWN);
    assert(phase == OPEN);
    /* The other ending: the opening fails; it cannot stay OPENING. */
    phase = CLOSED;
    go(FOCALIZED_HANDOVER_ENTRY_KEY);
    go(FOCALIZED_HANDOVER_RECOVER);
    go(FOCALIZED_HANDOVER_RELEASED);
    assert(phase == CLOSED);
    /* #3598: MENU pressed during the hold, as a finger presses it (the
     * emulator's contact input used to wait for stock and press after the
     * hold). Input changes the session at once: the machine has no state
     * for a held output, so ENTRY_KEY from CLOSED is the same handover
     * whether or not the output is switching, and the app owns the keys
     * from that press. Rendering follows display ownership: SHOWN comes only
     * once the new output's first picture is the menu's, after the hold. */
    phase = CLOSED;
    go(FOCALIZED_HANDOVER_ENTRY_KEY);
    assert(phase == OPENING);
    o = Focalized_handoverOwners(OPENING, (struct Focalized_HandoverFacts){.key_entry = 1});
    assert(o.input && o.screen);
    /* Keys pressed during the rest of the hold are the app's; a second
     * entry is refused, never queued. */
    assert(Focalized_handoverNext(OPENING, FOCALIZED_HANDOVER_ENTRY_KEY) == ILLEGAL);
    go(FOCALIZED_HANDOVER_SHOWN);
    assert(phase == OPEN);
    /* A switch during the open menu changes no phase: it stays open, as
     * stock's menu does (output_switch.c). A second MENU entry while open
     * is refused. */
    phase = OPEN;
    assert(Focalized_handoverNext(OPEN, FOCALIZED_HANDOVER_ENTRY_KEY) == ILLEGAL);
}

/* #3513: leaving playback quickly on the X-E2S, by PLAY or a half-press,
 * again and again. Each leave that finds an app open closes it, and the
 * presses that follow while it is CLOSING stay in CLOSING; session.c keeps
 * its first deadline (session_go_check.c), where before the machine each
 * one restarted it, so a close could be kept from ever finishing. Each
 * takeover of stock's own context that finds it gone comes back to CLOSED
 * without having taken anything. */
static void check_playback_exit(void)
{
    /* The menu opened in playback, then a half-press (stock closes its
     * menu: FollowStockClose) and PLAY presses while it closes. */
    phase = CLOSED;
    go(FOCALIZED_HANDOVER_ENTRY_KEY);
    go(FOCALIZED_HANDOVER_SHOWN);
    go(FOCALIZED_HANDOVER_CLOSE);
    assert(phase == CLOSING);
    for (int press = 0; press < 20; ++press) {
        assert(Focalized_handoverNext(CLOSING, FOCALIZED_HANDOVER_CLOSE) == CLOSING);
        go(FOCALIZED_HANDOVER_CLOSE);
        assert(phase == CLOSING);
    }
    /* A failure in the middle is absorbed: CLOSING already ends it. */
    go(FOCALIZED_HANDOVER_RECOVER);
    assert(phase == CLOSING);
    go(FOCALIZED_HANDOVER_RELEASED);
    assert(phase == CLOSED);
    /* A close request that arrives after CLOSED is refused, not a new close. */
    assert(Focalized_handoverNext(CLOSED, FOCALIZED_HANDOVER_CLOSE) == ILLEGAL);
    /* Stock's Q or menu glimpsed on the way out: the takeover finds it gone
     * and returns, owning nothing in between. */
    for (int round = 0; round < 20; ++round) {
        go(FOCALIZED_HANDOVER_ENTRY_STOCK);
        const struct Focalized_Owners o =
            Focalized_handoverOwners(OPENING, (struct Focalized_HandoverFacts){0});
        assert(!o.screen && !o.input && !o.display);
        go(FOCALIZED_HANDOVER_ABANDONED);
        assert(phase == CLOSED);
    }
}

int main(void)
{
    check_table();
    check_illegal();
    check_order();
    check_reachability();
    check_output_switch_menu();
    check_playback_exit();
    puts("handover: ok");
    return 0;
}
