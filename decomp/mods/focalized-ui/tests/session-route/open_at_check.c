/* Explicit links keep their tree path while stock stays on its own screen.
 * Exercise the production lifecycle entry, including a second link while
 * the menu is already open. */
#define X70MOD_H
#include "fm_mod_declarations.h"
#define FM_LOG_H
#define FM_LOG_TEXT(text, value) ((void)0)
#include "x70_menu.h"
#include "../../session_lifecycle.c"
#include <assert.h>
#include <stdio.h>

enum Focalized_SessionState Focalized_sessionPhase;
struct Focalized_SessionClose Focalized_sessionClose;
unsigned int stock_screen_session;
unsigned int Focalized_inputKeysDropped;
static FM_FocalMark input_mark;
static unsigned int opens, touches, restores;
static enum FM_FocalDisplayState display = FM_FOCAL_DISPLAY_RUNNING;
static struct Focalized_AppOpening opened;
static struct x70_menu_node native_root;

int FM_FocalHost_failed(void) { return 0; }
FM_FocalMark FM_FocalHost_inputMark(void) { return input_mark; }
int FM_FocalHost_tearingDown(void) { return 0; }
int FM_FocalHost_contextUsable(void) { return 1; }
int FM_FocalHost_givenToStock(void) { return 0; }
enum FM_FocalDisplayHold FM_FocalDisplay_held(void) { return FM_FOCAL_DISPLAY_FREE; }
int Focalized_fujimodStyle(void) { return 1; }
int Focalized_replacesStockMenu(void) { return 1; }
enum Focalized_AppChoice Focalized_styleApp(void) { return FOCALIZED_APP_MENU; }
int Focalized_shootingLayerShown(void) { return 1; }
enum Focalized_InputFocus Focalized_sessionStockFocus(void) { return FOCALIZED_INPUT_SHOOTING; }
enum FM_FocalDisplayState FM_FocalHost_displayState(void) { return display; }
int FM_FocalHost_displayHidden(void) { return 0; }
void Focalized_stockClassify(struct Focalized_StockState *out)
{
    memset(out, 0, sizeof *out);
    out->screen = FOCALIZED_STOCK_SHOOTING;
}
void FM_FocalHost_touchOpen(void) { ++touches; }
void Focalized_sessionStockRestoreSavedRow(void) { ++restores; }
int Focalized_sessionStockPrimePlace(struct Focalized_AppOpening *place)
{
    assert(Focalized_sessionRegistered());
    *place = (struct Focalized_AppOpening){.root = 1, .row = 4, .option = FM_ACTION_NONE};
    return 0;
}
const struct x70_menu_node *Focalized_sessionStockOpeningRoot(void) { return &native_root; }
#include "../../session_handover.c"
/* The handover machine's real table; a cause it refuses fails the check. */
void Focalized_sessionGo(enum Focalized_HandoverCause cause)
{
    const int next = Focalized_handoverNext(Focalized_sessionPhase, cause);
    assert(next != FOCALIZED_HANDOVER_ILLEGAL);
    if (next == FOCALIZED_HANDOVER_STAY) return;
    Focalized_sessionPhase = (enum Focalized_SessionState)next;
}
int Focalized_sessionOpenApp(enum Focalized_AppChoice choice, struct Focalized_AppOpening request,
                             enum Focalized_AppStatus status)
{
    assert(choice == FOCALIZED_APP_MENU && status == FOCALIZED_APP_OPEN);
    opened = request;
    ++opens;
    return 0;
}

static void expect_place(struct Focalized_AppOpening place, const struct Focalized_MenuItem *selection)
{
    assert(opened.root == place.root && opened.depth == place.depth);
    assert(memcmp(opened.path, place.path, place.depth * sizeof place.path[0]) == 0);
    assert(opened.row == place.row && opened.option == place.option);
    assert(opened.selection == selection && !opened.tab_rail);
}

int main(void)
{
    /* SET-UP > FUJIMOD SET-UP, focused on CHECK FOR UPDATES. */
    struct Focalized_AppOpening updates = {
        .root = 1, .path = {2, 3}, .depth = 2, .row = 4, .option = FM_ACTION_NONE,
    };
    struct Focalized_MenuItem selection = {.stock_parent = &native_root, .key = 10};
    Focalized_sessionPhase = FOCALIZED_SESSION_CLOSED;
    session_error = -1;
    input_mark = 42;
    assert(Focalized_sessionOpenAt(updates, &native_root, &selection) == 0);
    expect_place(updates, &selection);
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_OPENING);
    assert(opens == 1 && touches == 1 && restores == 1 && session_error == 0);
    assert(Focalized_sessionMenuEntry() && entry_taken() && !entry.request.over_menu);

    /* Another link repositions the open menu without closing it. */
    Focalized_sessionPhase = FOCALIZED_SESSION_OPEN;
    struct Focalized_AppOpening shooting = {
        .root = 1, .path = {5}, .depth = 1, .row = 6, .option = FM_ACTION_NONE,
    };
    assert(Focalized_sessionOpenAt(shooting, &native_root, &selection) == 0);
    expect_place(shooting, &selection);
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_OPEN);
    assert(opens == 2 && touches == 1 && restores == 1);

    /* An unavailable display cannot report a successful link opening. */
    Focalized_sessionPhase = FOCALIZED_SESSION_CLOSED;
    display = FM_FOCAL_DISPLAY_CLOSED;
    assert(Focalized_sessionOpenAt(updates, &native_root, &selection) == FOCALIZED_SESSION_ERROR_VIEW_OPEN);
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_CLOSED && opens == 2);

    /* An early MENU key down must not build a reusable menu from unbound rows. */
    display = FM_FOCAL_DISPLAY_RUNNING;
    assert(Focalized_sessionMount() == 1 && opens == 2);
    entry.registration = REGISTRATION_TAKEOVER_PENDING;
    assert(Focalized_sessionMount() == 0 && opens == 3);
    assert(entry.model.root == &native_root && opened.root == 1 && opened.row == 4);
    puts("explicit routes: closed, already open, unavailable display; startup mount");
    return 0;
}
