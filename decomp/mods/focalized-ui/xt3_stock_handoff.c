/* A row Focal does not draw, handed to stock's own menu on the X-T3: stock's menu opens, its cursor
 * walks to the row with stock's own keys, and the OK that ends the walk is stock's OK on the row.
 *
 * Stock's OK is a menu-state event handler (0x01c30e3c; 0x01c3444c is its twin in the second
 * handler table), the word at 0x021a8d78 of the handler table that starts at 0x021a8c64. It reads
 * the menu cursor (0x00f21c5c: the open table at menu_node, the cursor row index at menu_node + 8)
 * and switches on the table's property and the cursor row's key. Each case records the menu
 * engine's next step through ui_exe_record (0x00ffa060: the request words at 0x018c7598, which
 * the UI state machine runs after the handler returns), mostly 0x01d2e4ec(0x16, 0x25) and the
 * child step 0x01b82180, some with a row's own calls (WIRELESS COMMUNICATION: 0x01d1be80(9) and
 * the mode event 0x01d16164(8)). fn_record_menu_open, which records such a request, did nothing
 * when called from the key filter; the handler called outside the menu reads a closed menu. So the
 * hand-off presses the keys instead: MENU/OK while the menu is shut, LEFT from a tab's list to the
 * tab rail, UP or DOWN to the route's row, RIGHT from the rail into the tab, OK into each table on
 * the way and a last OK on the row. Which key comes next is read from stock's menu after each one
 * (it reopens on its last tab and may skip a dimmed row), and each table's remembered cursor
 * (menu_node + 0x418 + 4 * the table's key, read when stock opens it) is set to the route's row
 * first, so stock usually opens each table there.
 *
 * Keys go through lib/menu's injection (xpp_menu_post_checked_key), as the camera's own key events, after
 * the camera's keys are up. Stock takes a key over several UI events, and moving the rail onto
 * SET UP changes the UI mode (3 to 5, the menu shut for about 3 s), so after a key's release
 * stock's menu is read every XT3_HANDOFF_SETTLE_MS on the UI task (a one-shot stock timer posts
 * the read) until it changed and then held still for one read. A press of the camera's own keys
 * meanwhile ends the hand-off where stock's menu is; if nothing is drawn after it, the hand-off gives up.
 *
 * A hand-off that does not reach its row gives up (give_up): more than XT3_HANDOFF_KEY_LIMIT keys,
 * a route's row stock's table does not have, a last OK after which stock presented nothing, and above all
 * XT3_HANDOFF_WHOLE_MS from its start, counted by a timer of its own, so that it ends whatever the
 * keys do (a key of the camera's held down, which keeps the typed keys waiting; stock ignoring
 * them, which had each typed again every 4 s up to the key limit, over 3 minutes).
 *
 * No wait blocks a stock task: each is a one-shot stock timer whose callback, on stock's timer thread,
 * only posts to the UI task. What is left when one of the two is refused:
 * - a post (stock's UI queue is full): the timer is started again, XT3_HANDOFF_SETTLE_MS later;
 * - the timer of the whole at the start: nothing is typed and no spinner is shown, the page comes back;
 * - a read's timer on the UI task: the hand-off gives up at once;
 * - a read's timer after a refused post, or after a key that went back untyped: the timer of the whole ends the hand-off;
 * - the timer of the whole after a refused post, the last case, where no code of the hand-off's would run
 *   any more: the spinner is off from stock's next present on, and the camera's next key is stock's.
 * Emulator, X-T3 5.11, 2026-11-22: FLASH FUNCTION SETTING (7 keys) and MY MENU SETTING's ADD
 * ITEMS (17 keys, through the mode change) end on the screens stock's own OK opens.
 *
 * Stock's key actions do nothing while a request of its UI task is outstanding (Focalized_xt3StockRequestOpen below),
 * so a key is typed only when none is, the first one too: asked at the read, and again when lib/menu delivers the
 * press (stock_takes_keys), since stock can make a request in between.
 *
 * A route to a command (route.command: FORMAT's slots, RESET's menus, PIXEL MAPPING) types no key twice: stock may
 * only be slow with the first, and the second would arrive as an OK too many. Each key goes out once the effect of
 * the one before it is seen, and one without an effect ends the hand-off, so the last OK, the one that opens stock's
 * question, is the last key stock can get from it. The question opens on "no". BACK there, unless an OK of the
 * person's came first, goes back to the Focal row: the list under it is one Focal shows itself.
 *
 * A body whose UI state words are located has another way back, in a file of its own (xt3_stock_way_back.h, the way_*
 * calls here): DISP/BACK out of the row's screen leads back to the Focal page, on the row. */
#include "xt3_stock_handoff.h"
#include "x70_lifetime.h"
#include "x70_menu.h"
#include "xpp_menu_lists.h"
#include "focal_xt3_stock_ids.h"
#include <limits.h>
#include "x70_screen_overlay.h"
#include "x70_osd_frame.h"

extern char menu_node[];
extern volatile unsigned char menu_open;
extern volatile unsigned char ui_mode; /* the current mode; the byte at +3 is the one stock is going to, 0 for none */
extern volatile unsigned int xpp_menu_injected_keys;
extern int xpp_menu_post_checked_key(unsigned int code, int (*check)(void));

#define ROW_END (INT_MAX - 1) /* stock row-list end key */

/* The most reads that wait for stock's menu once a key of the hand-off has shut it (moving the rail onto SET
 * UP), counted twice per read. 0: as for any key, and OK is pressed at once while the UI is still in REC, as on
 * the X-T3. The X-T4's menu is shut for longer, and an OK sent meanwhile arrives after the change like a key of
 * the camera's own, which ends the hand-off: its target gives the wait a limit of its own, no key goes out
 * before it ends, and the whole hand-off has that much longer. */
#ifndef FOCAL_XT3_HANDOFF_SHUT_READS
#define FOCAL_XT3_HANDOFF_SHUT_READS 0
#endif

/* 1: leaving the row's stock screen goes back to the Focal row it was opened from. 0: it leaves the person
 * in stock's list. */
#ifndef FOCAL_XT3_HANDOFF_RETURNS
#define FOCAL_XT3_HANDOFF_RETURNS 0
#endif

enum {
    XT3_KEY_OK = 1, XT3_KEY_UP = 2, XT3_KEY_DOWN = 3, XT3_KEY_LEFT = 4, XT3_KEY_RIGHT = 5,
    XT3_KEY_BACK = 9,
    XT3_KEY_CODES = 16,             /* key events; the codes above are other UI events */
    XT3_MODE_REC = 3,
    XT3_MODE_PENDING = 3,           /* &ui_mode + 3 */
    XT3_NODE_CURSOR = 8,            /* menu_node + 8: the cursor's row index in the open table */
    XT3_CURSOR_KEYS = FOCALIZED_XT3_MENU_CURSOR_KEYS_OFFSET,        /* menu_node + 0x418 + 4 * key: each table's cursor row key */
    XT3_TABLE_KEYS = FOCALIZED_XT3_MENU_TABLE_KEYS,         /* the boot walk's table keys: 0 up to this */
    XT3_HANDOFF_KEY_LIMIT = 48,
    XT3_INJECTED_PER_KEY = 2,       /* a press and its release */
    XT3_HANDOFF_SETTLE_MS = 100,    /* how often stock's menu is read while a key takes effect */
    XT3_HANDOFF_SETTLE_READS = 40,  /* at most this many reads per key (4 s: entering SET UP
                                       changes the UI mode in about 3 s) */
    XT3_HANDOFF_CANCEL_READS = 10,  /* and this many after a key of the camera's (1 s) */
    XT3_HANDOFF_WHOLE_MS = FOCAL_XT3_HANDOFF_SHUT_READS ? 12000 + FOCAL_XT3_HANDOFF_SHUT_READS * XT3_HANDOFF_SETTLE_MS / 2 : 20000,
                                    /* the whole hand-off, with a dropped key (4 s) and room to spare.
                                       The longest seen: 7 s on a camera (X-S10 3.11, 16 keys, one of
                                       them typed again after 4 s); in the emulator 4.3 s (X-T3 5.11,
                                       ADD ITEMS, 16 keys, none dropped) and 11.6 s (X-T4 2.12, SENSOR
                                       CLEANING, 7.9 s of them stock opening SET UP) */
};

/* What a key changes: the menu flag, its open table and cursor, and the UI mode word. */
struct handoff_view { unsigned int open, table, cursor, mode; };

static void spinner_register(void);
static unsigned int now_ms(void);
static struct Focalized_Xt3StockRoute handoff_route;
static unsigned int handoff_active, handoff_keys_sent, handoff_injected_before, handoff_settle_reads;
static unsigned int handoff_last, handoff_start_ms; /* no key is left to type; when the hand-off began */
static unsigned int handoff_reopened; /* the last key shut stock's menu, and it came back */
static unsigned int handoff_untyped; /* the key that was due went back: stock had made a request by then */
static struct handoff_view handoff_sent, handoff_seen;
/* After the walk. The row's list is the route's last table. Stock's screen of the row is up while another
 * table is open (`handoff_inside`: that table; EDIT of a custom setting shows the I.Q. tab's own again); once a
 * key of the camera's own brings a list of the route back, or closes the menu with BACK, `returned` is due: the
 * hand-off presses BACK until stock's menu is closed (`handoff_closing`), then calls it. A row stock runs without
 * a table of its own (PIXEL MAPPING, a check box) shows no such change: there the list's parent counts, so its
 * list stays up for the next choice. */
enum { XT3_RETURN_READS = 20 }; /* reads of XT3_HANDOFF_SETTLE_MS after each release */
/* On the way out: a BACK that moved nothing in XT3_RETURN_KEY_READS reads is sent again. The first one waits
 * XT3_RETURN_FIRST_READS of them: stock drops a key that comes right after its list is back. */
enum { XT3_RETURN_KEY_READS = 10, XT3_RETURN_FIRST_READS = 6 };
static void (*handoff_returned)(void);
static unsigned int handoff_answered; /* an OK of the camera's own since the walk ended */
static unsigned int handoff_inside, handoff_closing, handoff_last_key, handoff_return_reads;
static void return_later(void);
static struct x70_timer handoff_limit_timer, handoff_settle_timer;
/* The overlay passes over stock's presents so far (lib/menu/screen-overlays), and their count at the pass
 * that drew the spinner last. */
extern volatile unsigned int x70_screen_overlay_passes[];
static volatile unsigned int spinner_pass;

extern char ui_screen_request[];
extern void ui_screen_request_send(void *request);
extern void xpp_menu_post_forget(void);

/* The states of the table machines stock's UI task runs its events through (X-S10 3.11: the halfwords at 0x02da316c, one
 * per machine; 0x01ec8ef8 runs an event). The target names them by their symbol, ui_machine_states, or
 * FOCAL_XP4_STOCK_UI_MACHINES is 0 where they are not located. */
#ifndef FOCAL_XP4_STOCK_UI_MACHINES
extern volatile unsigned short ui_machine_states[];
#define FOCAL_XP4_STOCK_UI_MACHINES ui_machine_states
#endif
enum {
    XT3_MACHINE_KEYS = 0x46,        /* which screen takes the camera's keys */
    XT3_KEYS_FOCUS_AREA = 0x1a,
    XT3_KEYS_FOCUS_AREA_MOVIE = 0x1b,
    XT3_KEYS_COLOR_ADJUSTMENT = 0x01, /* SET UP's EVF and LCD COLOR ADJUSTMENT; its MENU/OK never opens a menu */
};
static const volatile unsigned short *machines(void)
{
    return (const volatile unsigned short *)FOCAL_XP4_STOCK_UI_MACHINES;
}
/* The state of the key machine on the shooting screen with stock's menu shut, else 0. */
static unsigned int keys_without_menu(void)
{
    return !machines() || menu_open || ui_mode != XT3_MODE_REC ? 0 : machines()[XT3_MACHINE_KEYS];
}
int Focalized_xt3StockFocusArea(void)
{
    const unsigned int keys = keys_without_menu();
    return keys == XT3_KEYS_FOCUS_AREA || keys == XT3_KEYS_FOCUS_AREA_MOVIE;
}
int Focalized_xt3StockNeedsOk(void)
{
    return keys_without_menu() == XT3_KEYS_COLOR_ADJUSTMENT || Focalized_xt3StockFocusArea();
}

#include "xt3_stock_way_back.h"

/* The hand-off ends short of its row. UI task. Its keys still waiting to be typed are forgotten.
 * The loading spinner's last frame stays on the screen until stock presents again (below), and
 * stock, idle, does not: so the root opens the Focal page again where stock is on its shooting
 * screen (the page is back on the row, which can be pressed again), and where stock's own menu is
 * up part of the way, that menu is asked to draw again (the ui task's screen request, sent again;
 * lib/menu's x70_menu_redraw does the same on a SET UP page). */
static void give_up(void)
{
    if (way_gave_up()) return;
    handoff_active = handoff_closing = 0;
    handoff_returned = 0;
    xpp_menu_post_forget();
    if (!Focalized_xt3StockHandoffGaveUp() && menu_open) ui_screen_request_send(ui_screen_request);
}

/* The camera goes to a mode no route leads through (a computer on the USB cable, PLAY): the walk is over and the
 * spinner is off before stock draws that mode's screen, where nothing would redraw a spinner's last frame. A way back
 * is over too. */
void Focalized_xt3StockHandoffStop(void)
{
    way_stop();
    if (!handoff_active) return;
    if (!handoff_last) handoff_returned = 0; /* the row's screen did not open, or stock's list is being closed */
    handoff_active = handoff_closing = 0;
    xpp_menu_post_forget();
}

static struct handoff_view view(void)
{
    struct handoff_view now;
    now.open = menu_open;
    now.table = *(const volatile unsigned int *)menu_node;
    now.cursor = *(const volatile unsigned int *)(menu_node + XT3_NODE_CURSOR);
    now.mode = *(const volatile unsigned int *)&ui_mode;
    return now;
}

static int same_view(const struct handoff_view *a, const struct handoff_view *b)
{
    return a->open == b->open && a->table == b->table && a->cursor == b->cursor && a->mode == b->mode;
}

/* Stock's UI task marks each request it sent to another task and has no answer to yet in two words
 * (X-S10 3.11: 0x01c1afb0 and 0x01c1afb4, tested by its key actions through 0x011728e0), and its menu
 * drops a key that comes while one is marked. Opening the menu makes such a request (rec_setparam,
 * bit 12 of the first word): it is answered in about 80 ms in the emulator, where the key typed 200 ms
 * after the menu opened was always taken, and later on a camera, which dropped that key (X-S10 3.11,
 * 2026-12-23). A dropped key is typed again after its reads run out, 4 s; the last OK is not (stock's
 * OK is never typed twice into a screen that may ask a question), so WHITE BALANCE, whose walk at a
 * still position is the menu's OK and then the row's, stopped on stock's menu page with the row
 * highlighted. The target names the words by their symbol, ui_outstanding_requests, or the first
 * one's address in FOCAL_XP4_STOCK_UI_REQUESTS, 0 where it is not located: there nothing is waited for. */
#ifndef FOCAL_XP4_STOCK_UI_REQUESTS
extern volatile unsigned int ui_outstanding_requests[2];
#define FOCAL_XP4_STOCK_UI_REQUESTS ui_outstanding_requests
#endif
int Focalized_xt3StockRequestOpen(void)
{
    const volatile unsigned int *requests = (const volatile unsigned int *)FOCAL_XP4_STOCK_UI_REQUESTS;
    return requests && (requests[0] | requests[1]) != 0;
}

static int row_index(const struct menu_table *table, unsigned int key)
{
    int index;
    for (index = 0; (int)table->rows[index].key != ROW_END; ++index)
        if ((unsigned int)table->rows[index].key == key) return index;
    return -1;
}

static void settle_later(void);
static int settle_start(void);

/* lib/menu asks this on the UI task when the press is due, and drops the press and its release on a 0. The read that
 * chose the key found no request outstanding, but the press waits its turn in the UI task's queue, and stock can make
 * one before it: on a camera one came within 8 ms of the Focal page's close and was answered inside 100 ms, and the
 * first MENU/OK, typed in between, did nothing in three of four hand-offs and came again after its 4 s (X-S10 3.11,
 * 2026-12-26). The reads go on instead, and choose again from where stock's menu is then. lib/menu is inside its
 * queue here, so nothing gives up: without a timer for the next read, the timer of the whole ends the hand-off. */
static int stock_takes_keys(void)
{
    if (!Focalized_xt3StockRequestOpen() && way_sends()) return 1;
    handoff_untyped = 1;
    handoff_last = 0; /* the spinner stays until the last OK really goes */
    --handoff_keys_sent;
    (void)settle_start();
    return 0;
}

static void send(unsigned int key)
{
    if (++handoff_keys_sent > XT3_HANDOFF_KEY_LIMIT) {
        give_up();
        return;
    }
    handoff_injected_before = xpp_menu_injected_keys;
    handoff_untyped = 0;
    handoff_sent = view();
    /* With a request that outlasted the reads the key is typed all the same, as before a request was waited for. */
    if (xpp_menu_post_checked_key(key, Focalized_xt3StockRequestOpen() ? 0 : stock_takes_keys)) give_up();
}

static void settle_post(void);

/* The last key found stock's menu open and shut it, on a body that waits for it to come back. */
static int shut_by_key(void)
{
    return FOCAL_XT3_HANDOFF_SHUT_READS != 0 && handoff_keys_sent && !handoff_last && handoff_sent.open && !menu_open;
}

/* The reads the last key's effect may take. */
static unsigned int reads_limit(void)
{
    if (shut_by_key()) return FOCAL_XT3_HANDOFF_SHUT_READS;
    return handoff_closing ? XT3_RETURN_KEY_READS : XT3_HANDOFF_SETTLE_READS;
}

/* A route to a command: the key typed last must not be typed again. One that went back untyped never reached stock. */
static int typed_once(void)
{
    return handoff_route.command && handoff_keys_sent && !handoff_closing && !handoff_untyped;
}

/* The next key, from where stock's menu is now. */
static void step(void)
{
    const struct menu_table *open = *(const struct menu_table *const *)menu_node;
    unsigned int level, cursor = *(const volatile unsigned int *)(menu_node + XT3_NODE_CURSOR);
    int want;
    if (handoff_closing) {
        if (menu_open && open) send(XT3_KEY_BACK);
        else if (ui_mode == XT3_MODE_REC) {
            void (*const returned)(void) = handoff_returned;
            handoff_active = handoff_closing = 0;
            handoff_returned = 0;
            if (returned) returned();
        } else if (++handoff_settle_reads < reads_limit()) settle_later(); /* leaving SET UP */
        else give_up();
        return;
    }
    if (!menu_open || !open) {
        /* Between modes: the rail's step onto SET UP shuts stock's menu, leaves the mode at REC with SET UP's pending
         * for a while, and SET UP's menu opens some time after the mode changed. MENU/OK is only for a shut menu on the
         * shooting screen, so nothing is typed, and the limit of the whole hand-off ends a wait that lasts too long
         * (X-T4 2.12 emulator, 2026-12-25: a MENU/OK went out while the mode was pending, and 4 s of reads after it
         * ran out before SENSOR CLEANING's SET UP menu had opened). */
        if (ui_mode != XT3_MODE_REC || (&ui_mode)[XT3_MODE_PENDING]) {
            handoff_settle_reads = 0; /* the menu that opens is to hold still for a read, as after a key */
            settle_later();
        } else if (!typed_once() && (!shut_by_key() || handoff_settle_reads >= reads_limit())) send(XT3_KEY_OK);
        else if (++handoff_settle_reads < reads_limit()) settle_later();
        else give_up();
        return;
    }
    for (level = 0; level < handoff_route.count && handoff_route.table[level] != open; ++level) {}
    if (level == handoff_route.count) {
        /* A table off the route: a tab's list goes to the rail, anything deeper back up. */
        send((const void *)(unsigned long)open->parent == handoff_route.table[0] ? XT3_KEY_LEFT : XT3_KEY_BACK);
        return;
    }
    want = row_index(open, handoff_route.row[level]);
    if (want < 0) {
        give_up();
        return;
    }
    if (cursor != (unsigned int)want) {
        send((unsigned int)want > cursor ? XT3_KEY_DOWN : XT3_KEY_UP);
        return;
    }
    if (level + 1u == handoff_route.count) { /* stock's OK on the row ends the walk */
        handoff_last = 1; /* and the spinner, before stock draws the row's own screen */
        way_due(open);
        send(XT3_KEY_OK);
        handoff_inside = 0;
        return;
    }
    send(level ? XT3_KEY_OK : XT3_KEY_RIGHT);
}

/* way_whole_ms after the start (the stock timer thread posts the check to the UI task): a
 * hand-off still running gives up. The time is checked too: a timer of an earlier hand-off that
 * had fired before this one began is not this one's. */
static void limit_read(void)
{
    if (handoff_active && now_ms() - handoff_start_ms >= way_whole_ms() - XT3_HANDOFF_SETTLE_MS) give_up();
}
static void limit_post(void)
{
    if (!handoff_active || !x70_menu_post(limit_read)) return;
    if (x70_timer_start(&handoff_limit_timer, X70_TIMER_ONESHOT, XT3_HANDOFF_SETTLE_MS, limit_post))
        handoff_last = 1; /* the spinner is off with stock's next present */
}

/* The timer of the whole starts, and any read's stops. 0: it does not start. */
static int limit_start(void)
{
    handoff_start_ms = now_ms();
    (void)x70_timer_stop(&handoff_limit_timer);
    (void)x70_timer_stop(&handoff_settle_timer);
    return x70_timer_start(&handoff_limit_timer, X70_TIMER_ONESHOT, way_whole_ms(), limit_post) == 0;
}

void Focalized_xt3StockHandoffStart(const struct Focalized_Xt3StockRoute *next)
{
    unsigned int level;
    if (!next->count || next->count > FOCALIZED_XT3_STOCK_ROUTE_LEVELS) return;
    way_begin();
    spinner_register();
    handoff_route = *next;
    for (level = 1; level < handoff_route.count; ++level) {
        unsigned int key = ((const struct menu_table *)handoff_route.table[level])->index;
        if (key < XT3_TABLE_KEYS)
            ((volatile unsigned int *)(menu_node + XT3_CURSOR_KEYS))[key] = handoff_route.row[level];
    }
    handoff_keys_sent = handoff_last = handoff_settle_reads = handoff_reopened = handoff_untyped = 0;
    handoff_injected_before = xpp_menu_injected_keys;
    handoff_closing = handoff_answered = 0;
    handoff_returned = 0;
    if (!limit_start()) {
        handoff_active = 0;
        (void)x70_menu_post(give_up); /* not from here: the page is closing */
        return;
    }
    handoff_active = 1;
    settle_post(); /* the first key, once stock has no request outstanding: closing the Focal page may make one */
}

void Focalized_xt3StockHandoffReturns(void (*returned)(void))
{
    if (FOCAL_XT3_HANDOFF_RETURNS && handoff_active) handoff_returned = returned;
}

void Focalized_xt3StockHandoffForget(void)
{
    handoff_returned = 0;
    if (handoff_closing) handoff_active = handoff_closing = 0;
}

static void return_read(void)
{
    const struct menu_table *open = *(const struct menu_table *const *)menu_node;
    const unsigned int last = handoff_route.count - 1u;
    unsigned int level, left = 0;
    if (!handoff_returned || handoff_closing) return;
    if (handoff_active) { /* the last OK's own reads are not over */
        if (handoff_last) return_later();
        return;
    }
    if (!menu_open || !open) {
        if (ui_mode != XT3_MODE_REC) return_later(); /* between modes, or playback */
        else if (handoff_last_key == XT3_KEY_BACK) left = 1;
        else if (handoff_return_reads >= XT3_RETURN_READS) handoff_returned = 0; /* gone to shooting */
        else return_later();
    } else {
        const unsigned int table = (unsigned int)(unsigned long)open;
        for (level = 0; level <= last && handoff_route.table[level] != open; ++level) {}
        if (handoff_inside) left = level && level <= last && table != handoff_inside;
        else if (level <= last && handoff_last_key == XT3_KEY_BACK &&
                 (level < last || (handoff_route.command && !handoff_answered))) left = 1;
        else if (level != last) handoff_inside = table;
    }
    if (!left) {
        return_later();
        return;
    }
    handoff_keys_sent = handoff_last = handoff_settle_reads = handoff_reopened = handoff_untyped = 0;
    if (!limit_start()) {
        handoff_returned = 0; /* stock's list stays */
        return;
    }
    handoff_closing = handoff_active = 1;
    if (!menu_open || !open) {
        step();
        return;
    }
    handoff_sent = handoff_seen = view();
    handoff_injected_before = xpp_menu_injected_keys;
    handoff_settle_reads = XT3_RETURN_KEY_READS - XT3_RETURN_FIRST_READS;
    settle_later();
}
static struct x70_timer return_timer;
static void return_post(void) { (void)x70_menu_post(return_read); }
static void return_later(void)
{
    if (handoff_return_reads++ < XT3_RETURN_READS)
        (void)x70_timer_start(&return_timer, X70_TIMER_ONESHOT, XT3_HANDOFF_SETTLE_MS, return_post);
}

/* Nothing more is typed: the hand-off stops where stock's menu is, and only sees the spinner off the screen, as after
 * the last OK. */
static void stop_here(void)
{
    xpp_menu_post_forget();
    if (!handoff_last) handoff_returned = 0; /* after the last OK: a key on the row's own screen */
    handoff_closing = 0;
    handoff_last = 1;
    handoff_sent = handoff_seen = view();
    handoff_settle_reads = XT3_HANDOFF_SETTLE_READS - XT3_HANDOFF_CANCEL_READS;
    (void)settle_start(); /* where it does not start, the timer of the whole is left */
}

int Focalized_xt3StockHandoffPress(unsigned int key)
{
    if (key >= XT3_KEY_CODES) return 0;
    if (handoff_active && xpp_menu_injected_keys != handoff_injected_before) return 1;
    if (key == XT3_KEY_OK) handoff_answered = 1;
    if (!handoff_active) return 0;
    stop_here(); /* the camera's own key */
    return 0;
}

/* Stock takes a key in more than one UI event (opening the menu, entering SET UP), so the next key
 * waits until stock's menu changed, then held still for one read and stock has no request outstanding
 * (Focalized_xt3StockRequestOpen), or until the reads run out. The first key has no change of the menu to wait for,
 * nor has a key that went back untyped (stock_takes_keys). */
static void settle_read(void);
/* The stock timer thread, and the UI task for the first read: the read runs on the UI task. */
static void settle_post(void)
{
    if (!handoff_active || !x70_menu_post(settle_read)) return;
    (void)x70_timer_start(&handoff_settle_timer, X70_TIMER_ONESHOT, XT3_HANDOFF_SETTLE_MS, settle_post);
}
/* UI task. A start leaves a timer that is still running alone, so that one is stopped first. */
static int settle_start(void)
{
    (void)x70_timer_stop(&handoff_settle_timer);
    return x70_timer_start(&handoff_settle_timer, X70_TIMER_ONESHOT, XT3_HANDOFF_SETTLE_MS, settle_post);
}
static void settle_later(void) { if (settle_start()) give_up(); }

/* After the last OK the hand-off only sees the spinner off the screen, which stock's next present does. Stock's
 * menu state cannot tell whether the OK was taken: WHITE BALANCE's CUSTOM 1 to 3 open their measuring screen with
 * table, cursor and mode as they were (X-S10 3.11 emulator, 2026-12-24: the screen was up 1.1 s after the OK, and
 * the hand-off ran on until 4.2 s after it, then asked stock to draw again). */
static void settle_read(void)
{
    struct handoff_view now;
    int moving;
    if (!handoff_active || way_read()) return;
    if (handoff_last && x70_screen_overlay_passes[0] != spinner_pass) {
        handoff_active = 0; /* stock presented without the spinner since the last OK: nothing is left to do */
        return;
    }
    now = view();
    moving = !handoff_untyped && (handoff_keys_sent || handoff_last || handoff_closing) &&
        (same_view(&now, &handoff_sent) || !same_view(&now, &handoff_seen));
    if (FOCAL_XT3_HANDOFF_SHUT_READS != 0 && !handoff_last && !handoff_reopened && now.open && handoff_sent.open &&
        !handoff_seen.open) {
        handoff_reopened = 1; /* the long wait is over: once per key, a new count for the menu to hold still */
        handoff_settle_reads = 0;
    }
    if (++handoff_settle_reads < reads_limit() && (moving || Focalized_xt3StockRequestOpen())) {
        handoff_seen = now;
        settle_later();
        return;
    }
    if (!handoff_last) {
        if (typed_once() && same_view(&now, &handoff_sent)) give_up();
        else step();
    } else if (same_view(&now, &handoff_sent)) give_up(); /* the spinner is still on the screen */
    else handoff_active = 0; /* the row's own screen is up */
}

void Focalized_xt3StockHandoffReleased(unsigned int key)
{
    if (way_released()) return;
    if (handoff_returned && !handoff_closing && (!handoff_active || handoff_last) && key < XT3_KEY_CODES) {
        handoff_last_key = key;
        handoff_return_reads = 0;
        return_later();
    }
    if (!handoff_active || xpp_menu_injected_keys - handoff_injected_before < XT3_INJECTED_PER_KEY) return;
    handoff_injected_before = xpp_menu_injected_keys; /* this key's wait starts once */
    handoff_settle_reads = handoff_reopened = 0;
    handoff_seen = handoff_sent;
    settle_later();
}

/* A loading spinner over the walk: stock's menu pages and its shut menu while it enters SET UP
 * (about 3 s) are covered by a black screen with twelve dots in a ring, the bright one going round,
 * so the camera does not look hung. A foreground painter (lib/menu/screen-overlays) draws it on
 * every stock present while the hand-off runs, and on none once the last OK is typed.
 *
 * The painter runs only inside stock's presents of the screen, and stock presents only when it draws:
 * the dot goes round only while stock draws, and a spinner frame stays on the screen until stock's
 * next present. So the spinner must be off before stock draws the row's own screen, after which stock
 * presents nothing more until a key (X-S10 3.11 emulator: the open CONNECTION MODE list is presented
 * four times, 0.4 to 1.8 s after the last OK, then not again). It was kept on by the clock for 300 ms
 * after the last OK, to cover the menu page until the row's screen came. A camera drew its list
 * inside that time: the spinner stayed over the open list for as long as the owner waited, over a
 * minute, and DOWN then showed the list (X-S10 3.11, 2026-12-23). */
extern int dispatch_get_milliseconds(int *milliseconds);
enum { SPINNER_DOTS = 12, SPINNER_DOT = 8, SPINNER_STEP_MS = 80 };
/* Dot centres, clockwise from the top, 26 px from the middle of the 720 x 480 layout. */
static const signed char spinner_x[SPINNER_DOTS] = {0, 13, 23, 26, 23, 13, 0, -13, -23, -26, -23, -13};
static const signed char spinner_y[SPINNER_DOTS] = {-26, -23, -13, 0, 13, 23, 26, 23, 13, 0, -13, -23};
/* The head and its two followers, then the rest (ARGB). */
static const unsigned int spinner_color[4] = {0xffffffffu, 0xffb0b0b0u, 0xff707070u, 0xff383838u};
static unsigned char spinner_registered;

static unsigned int now_ms(void)
{
    int ms = 0;
    (void)dispatch_get_milliseconds(&ms);
    return (unsigned int)ms;
}

static int spinner_visible(void)
{
    return handoff_active && !handoff_last ? way_spins_typing() : way_spins();
}

static void spinner_dot(int x, int y, unsigned int argb) /* an 8 px dot with cut corners */
{
    x70_osd_fill_rect(x + 2, y, SPINNER_DOT - 4, SPINNER_DOT, argb);
    x70_osd_fill_rect(x, y + 2, SPINNER_DOT, SPINNER_DOT - 4, argb);
    x70_osd_fill_rect(x + 1, y + 1, SPINNER_DOT - 2, SPINNER_DOT - 2, argb);
}

/* The X-T3 covers the whole screen. The X-T4's overlay library paints a foreground painter into the 900 x 600
 * surface at every LCD programming, and that pass starved stock's timer and UI tasks: with the cover up the
 * hand-off's 100 ms settle timer fired once in 4 G instructions and then not at all, the walk stopped after
 * its first key on I.Q., and the camera's keys were dropped (emulator, X-T4 2.12, 2026-12-16; without the
 * painter the same walk sent 21 keys in 0.74 G instructions). The X-T4's spinner is the ring on a small panel:
 * each body's target names half its cover's width and height. */
enum { SPINNER_COVER_HALF_WIDTH = FOCAL_XP4_HANDOFF_COVER_HALF_WIDTH,
       SPINNER_COVER_HALF_HEIGHT = FOCAL_XP4_HANDOFF_COVER_HALF_HEIGHT };

static void spinner_draw(void)
{
    unsigned int head = now_ms() / SPINNER_STEP_MS % SPINNER_DOTS, i;
    spinner_pass = x70_screen_overlay_passes[0];
    x70_osd_frame_layout(720u, 480u); /* the viewfinder stretches it as the stock menu */
    x70_osd_fill_rect(360 - SPINNER_COVER_HALF_WIDTH, 240 - SPINNER_COVER_HALF_HEIGHT,
                      2 * SPINNER_COVER_HALF_WIDTH, 2 * SPINNER_COVER_HALF_HEIGHT, 0xff000000u);
    for (i = 0; i < SPINNER_DOTS; ++i) {
        unsigned int age = (head + SPINNER_DOTS - i) % SPINNER_DOTS;
        spinner_dot(360 + spinner_x[i] - SPINNER_DOT / 2, 240 + spinner_y[i] - SPINNER_DOT / 2,
                    spinner_color[age < 3u ? age : 3u]);
    }
}

static void spinner_register(void)
{
    if (spinner_registered) return;
    spinner_registered = !x70_screen_overlay_register_foreground_feature(spinner_draw, spinner_visible, 0);
}
