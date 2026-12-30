/* The hand-over of a row to stock's menu on the X-Processor 4 (xt3_stock_handoff.c), against a small stock
 * menu: when the walk's last MENU/OK is typed, how the hand-over ends, and what is on the LCD then.
 *
 * The stock side here does what was seen on the X-S10 3.11 (emulator, 2026-12-24): its menu opens on MENU/OK, a
 * key is taken by the open table, and it presents the screen some time after it changed. Stock's screens for CUSTOM 1
 * to 3 of WHITE BALANCE open over the list and leave the menu flag, the open table, its cursor and the UI mode as
 * they were. It drops every key that comes while a request of its UI task is outstanding, and opening its menu makes
 * one (rec_setparam, the first word's bit 12). */
#include "xt3_stock_handoff.h"
#include "input_profile.h"
#include "x70_lifetime.h"
#include "x70_menu.h"
#include "xpp_menu_lists.h"
#include "x70_screen_overlay.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { OK = 1, UP = 2, DOWN = 3, LEFT = 4, RIGHT = 5, S1 = 7, BACK = 9, PLAY = 10, REC = 3, PLAYBACK = 4, SET_UP = 5, OFF = 14, PENDING = 3 };
enum { DIAGONAL = FOCAL_XP4_KEY_STICK_DIAGONALS }; /* the focus stick up and to the right */
enum { KEYS = 0x46, MENU = 0x47, SET_UP_MENU_STATE = 0x48, SHOOTING_KEYS = 0x06, FOCUS_AREA_KEYS = 0x1a, FOCUS_AREA_MOVIE_KEYS = 0x1b, MENU_KEYS = 0x2a, ADJUSTMENT_KEYS = 0x01, QUESTION = 5, SET_UP_LIST_UP = 3, INFORMATION_UP = 0x5c }; /* stock's UI machines, and states */
enum lcd { SHOOTING, RAIL, PAGE, LIST, ROW_SCREEN, INNER_SCREEN, FRAME, FOCAL, RING }; /* what a screen shows; RING: the hand-over's cover */

/* Stock's menu state, by the names the target gives it. */
_Alignas(8) char menu_node[0x1000];
volatile unsigned char menu_open;
_Alignas(4) volatile unsigned char ui_mode[4] = {REC}; /* the mode, the two before it, and the one stock is going to */
volatile unsigned int xpp_menu_injected_keys, x70_screen_overlay_passes[2];
unsigned int ui_outstanding_requests[2]; /* stock's */
volatile unsigned short ui_machine_states[0x60];

static const struct menu_row rail_rows[] = {{1, 0}, {2, 0}, {XPP_MENU_ROW_END, 0}};
static const struct menu_row page_rows[] = {{0x10, 0}, {0x11, 0}, {0x12, 0}, {XPP_MENU_ROW_END, 0}};
static const struct menu_row list_rows[] = {{0x20, 0}, {0x21, 0}, {0x22, 0}, {0x23, 0}, {XPP_MENU_ROW_END, 0}};
static const struct menu_table rail = {.index = 1, .rows = rail_rows}, page = {.index = 2, .rows = page_rows},
                               list = {.index = 3, .rows = list_rows}, child = {.index = 4, .rows = page_rows},
                               inner = {.index = 5, .rows = page_rows};
/* The rail's second tab, its page's third row, that row's list, the list's fourth row. */
static struct Focalized_Xt3StockRoute route = {.count = 3, .table = {&rail, &page, &list}, .row = {2, 0x12, 0x23}};

/* One case: what stock does with the last MENU/OK. */
static struct {
    int drops_last_ok;      /* takes no notice of it */
    int opens_a_table;      /* the row opens a table of its own, as an ordinary list does */
    int first_present_ms;   /* from a change to its first present */
    int presents;           /* how many follow, 400 ms apart; 0: none for the row's screen */
    int ignores_every_key;
    int key_held;           /* a key of the camera's is down: nothing is typed */
    unsigned int answer_ms; /* how long the request is outstanding that opening the menu makes; 0: it makes none */
    unsigned int asked_ms;  /* one is outstanding when the hand-over starts, for this long */
    struct { unsigned int at, ms; } asks;   /* stock makes one `at` ms after the start, for `ms` */
    /* What stock refuses. Times are from the start of the hand-over. */
    struct { unsigned int at, ms; } no_posts, no_timers;    /* for `ms` from `at` on */
    unsigned int one_post_at;                               /* the first post from then on */
    unsigned int no_room_for_key;                           /* lib/menu has no room for the hand-over's nth key */
    struct { unsigned int at; int ignored; } camera_key;    /* a press of the camera's own */
    unsigned int draws_at;                                  /* stock presents its screen by itself */
    /* Stock's menu opens on the rail, whose second tab is SET UP: at the step onto it stock shuts its menu, the mode is pending for the first time and SET UP's menu
     * opens the second time after that. */
    struct { unsigned int pending_ms, opens_ms; } set_up;
    unsigned int late_key, late_ms;                         /* it takes the hand-over's nth key this much later */
    /* The row's screen, and the camera's own keys on it. */
    enum { A_TABLE_OR_NOTHING, A_QUESTION, INFORMATION, FOCUS_AREA, OVER_THE_LIVE_IMAGE } opens;
    struct { unsigned int at, key, hold; } keys[8];         /* in the order of their times, each with its release */
    unsigned int leaves_set_up_ms;                          /* the menu is shut in SET UP's mode: until the shooting screen */
    int stick;                                              /* LEFT and a diagonal on the shooting screen open FOCUS AREA */
    unsigned int off_at;                                    /* the power switch: stock's mode changes */
    unsigned int ignores_keys_from;                         /* stock takes none from then on */
    unsigned int page_draws_ms;                             /* the Focal page is open: until its first frame can be painted */
    unsigned int page_shows_ms;                             /* and from there until it is on the LCD */
    int page_never_draws;
} stock;

static unsigned int now, started, redraws, reopened, ok_on_the_row, last_ok_at, over_at, taken, dropped;
static unsigned int typed, pressed, posts_refused, timers_refused, rings, untyped;
static unsigned int left_at, back_at, kept, flashes, display_changes, camera_keys_down, opened_fresh, reopened_as_left; /* the way back */
static const unsigned int *own_keys; /* more keys of the camera's, 500 ms apart from 2 s on */
static unsigned int own_key_count;
static int in_check, key_is_down; /* a typed one */
static int page_up;                 /* the Focal page is open */
static unsigned int page_frame;     /* and has a frame */
static unsigned int pressed_unseen; /* keys it took before that */
int Focalized_xt3RootMenuUp(void) { return page_up; }
unsigned int xpp_osd_publish_published_sequence(void) { return page_frame; }
static unsigned int frames, frame_on_lcd; /* numbered through all pages */
unsigned int xpp_osd_publish_acknowledged_sequence(void) { return frame_on_lcd; }
static enum lcd shown, wanted;

int dispatch_get_milliseconds(int *ms) { *ms = (int)now; return 0; }
void x70_osd_frame_layout(unsigned int width, unsigned int height) { (void)width; (void)height; }
unsigned int x70_osd_fill_rect(int x, int y, unsigned int w, unsigned int h, unsigned int argb)
{
    (void)x; (void)y; (void)w; (void)h; (void)argb;
    shown = RING;
    ++rings;
    return 0;
}

/* Things to come: timers, presents, keys. */
enum kind { NOTHING, TIMER, PRESENT, KEY_DOWN, KEY_UP, ANSWER, POST, CAMERA_KEY, MODE, SET_UP_MENU, LATE_KEY, ASKS,
            PRESS, RELEASE, SHOOTING_MODE, POWER, PAGE_DRAWN, SET_UP_LIST };
/* `key` of a timer: its milliseconds. */
static struct event { enum kind kind; unsigned int at, key; void (*callback)(void); struct x70_timer *timer; } events[64];

static void later(enum kind kind, unsigned int ms, unsigned int key, void (*callback)(void), struct x70_timer *timer)
{
    unsigned int i;
    for (i = 0; events[i].kind; ++i) assert(i + 1 < sizeof(events) / sizeof(events[0]));
    events[i] = (struct event){kind, now + ms, key, callback, timer};
}

int x70_timer_stop(struct x70_timer *timer)
{
    for (unsigned int i = 0; i < sizeof(events) / sizeof(events[0]); ++i)
        if (events[i].kind == TIMER && events[i].timer == timer) events[i].kind = NOTHING;
    return 0;
}
int x70_timer_start(struct x70_timer *timer, unsigned int id, unsigned int ms, void (*callback)(void))
{
    assert(id == X70_TIMER_ONESHOT);
    if (now - started - stock.no_timers.at < stock.no_timers.ms) return ++timers_refused, -1;
    later(TIMER, ms, ms, callback, timer);
    return 0;
}
/* The callback runs at the UI task's next event. */
int x70_menu_post(void (*callback)(void))
{
    if (stock.one_post_at && now - started >= stock.one_post_at) {
        stock.one_post_at = 0;
        return ++posts_refused, -5;
    }
    if (now - started - stock.no_posts.at < stock.no_posts.ms) return ++posts_refused, -5;
    later(POST, 1, 0, callback, 0);
    return 0;
}

static void (*ring_draw)(void);
static int (*ring_visible)(void);
int x70_screen_overlay_register_foreground_feature(void (*draw)(void), int (*visible)(void), unsigned int feature)
{
    (void)feature;
    ring_draw = draw;
    ring_visible = visible;
    return 0;
}

/* One present of stock's: the screen it drew, then the overlay pass over it (screen-overlays/registry.c): the Focal
 * page's frame, when there is one, and the ring. Stock's drawing runs behind its menu: what is drawn is the screen of
 * the change that asked for it. */
static void present(enum lcd drawn)
{
    int visible = ring_visible && ring_visible();
    ++x70_screen_overlay_passes[0];
    shown = page_up && page_frame ? FOCAL : drawn;
    if (shown == FOCAL) frame_on_lcd = page_frame;
    if (shown == FOCAL && !back_at) back_at = now;
    if (left_at && !visible && (shown == LIST || shown == PAGE || shown == RAIL)) ++flashes; /* stock's own menu is seen */
    if (visible) {
        ++x70_screen_overlay_passes[1];
        ring_draw();
    }
}

static void changed(enum lcd screen)
{
    wanted = screen;
    for (int i = 0; i < stock.presents; ++i) later(PRESENT, (unsigned int)(stock.first_present_ms + 400 * i), i ? 0 : 1u + screen, 0, 0);
}

static void page_opens(void)
{
    page_up = 1, page_frame = 0;
    changed(SHOOTING);
    if (!stock.page_never_draws) later(PAGE_DRAWN, stock.page_draws_ms + 1, 0, 0, 0);
}

static void place(const struct menu_table *table, unsigned int cursor)
{
    memcpy(menu_node, &table, sizeof(table));
    memcpy(menu_node + 8, &cursor, sizeof(cursor));
}

void disp_osd_present_request(void)
{
    ++redraws;
    later(PRESENT, 1, 0, 0, 0);
}
static int (*key_check)(void); /* asked when the key is due (lib/menu/xpp/post.c) */
void xpp_menu_post_forget(void)
{
    assert(!in_check); /* post.c is inside its queue while it asks */
    if (key_is_down) return; /* the release of a key that went stays */
    for (unsigned int i = 0; i < sizeof(events) / sizeof(events[0]); ++i)
        if (events[i].kind == KEY_DOWN || events[i].kind == KEY_UP) events[i].kind = NOTHING;
}
static int reopen(int as_left)
{
    if (menu_open || ui_mode[0] != REC || ui_mode[PENDING]) return 0; /* xt3_root.c's xt3_stays_in_rec */
    ++reopened;
    reopened_as_left = as_left;
    page_opens();
    return 1;
}
int Focalized_xt3StockHandoffGaveUp(void) { return reopen(1); }
int Focalized_xt3StockHandoffOpenMenu(void) { return reopen(0); }

int xpp_menu_post_checked_key(unsigned int key, int (*check)(void))
{
    assert(!in_check);
    key_check = check;
    if (++typed == stock.no_room_for_key) return -16;
    if (stock.key_held) return 0;
    later(KEY_DOWN, 20, key, 0, 0);
    later(KEY_UP, 40, key, 0, 0);
    return 0;
}

/* Stock's UI task asks another task for something: the answer comes `ms` later. */
static void stock_asks(unsigned int ms)
{
    ui_outstanding_requests[0] |= 1u << 12;
    later(ANSWER, ms, 0, 0, 0);
}

/* What stock's menu has over its list: in SET UP's mode another machine of its UI task has it, and the shooting mode's stays
 * at its list (X-S10 3.11 emulator, 2026-12-30). */
static volatile unsigned short *over_the_list(void)
{
    return &ui_machine_states[ui_mode[0] == SET_UP ? SET_UP_MENU_STATE : MENU];
}
static unsigned int list_up(void) { return ui_mode[0] == SET_UP ? SET_UP_LIST_UP : 0; }

static void stock_takes(unsigned int key)
{
    const struct menu_table *open;
    unsigned int cursor;
    memcpy(&open, menu_node, sizeof(open));
    memcpy(&cursor, menu_node + 8, sizeof(cursor));
    if (stock.ignores_every_key || (stock.ignores_keys_from && now - started >= stock.ignores_keys_from) || ui_outstanding_requests[0] || ui_outstanding_requests[1]) {
        ++dropped;
        return;
    }
    ++taken;
    if (!menu_open) {
        if (ui_machine_states[KEYS] == FOCUS_AREA_KEYS) {
            if (key != OK && key != S1) return;
            ui_machine_states[KEYS] = SHOOTING_KEYS;
            left_at = now;
            changed(SHOOTING);
            return;
        }
        if (ui_machine_states[KEYS] == ADJUSTMENT_KEYS) { /* EVF COLOR ADJUSTMENT: from SET UP, over the live image */
            if (key != BACK && key != OK) return;
            ui_machine_states[KEYS] = MENU_KEYS;
            ui_mode[PENDING] = SET_UP;
            later(SET_UP_LIST, stock.set_up.pending_ms, 0, 0, 0);
            return;
        }
        if (key == BACK) {
            ++display_changes; /* DISP */
            return;
        }
        if ((key == LEFT || key == DIAGONAL) && stock.stick) {
            ui_machine_states[KEYS] = FOCUS_AREA_KEYS;
            changed(FRAME);
            return;
        }
        if (key == S1) return;
        assert(key == OK && ui_mode[0] == REC && !ui_mode[PENDING]);
        menu_open = 1;
        ui_machine_states[KEYS] = MENU_KEYS;
        if (stock.answer_ms) stock_asks(stock.answer_ms);
        place(stock.set_up.opens_ms ? &rail : &page, 0);
        changed(stock.set_up.opens_ms ? RAIL : PAGE);
    } else if (key == S1 || (key == BACK && (open == &page || open == &rail))) {
        menu_open = 0;
        ui_machine_states[KEYS] = SHOOTING_KEYS;
        if (ui_mode[0] != REC) {
            ui_mode[PENDING] = REC;
            later(SHOOTING_MODE, stock.leaves_set_up_ms, 0, 0, 0);
        } else changed(SHOOTING);
    } else if (key == DIAGONAL) {
        return; /* nothing in its menu */
    } else if (*over_the_list() != list_up()) {
        if (key != BACK && !(key == OK && *over_the_list() == INFORMATION_UP)) return;
        *over_the_list() = list_up();
        left_at = now;
        changed(LIST);
    } else if (open == &inner && key == BACK) {
        place(&child, 0);
        changed(ROW_SCREEN);
    } else if (open == &child && key == BACK) {
        place(&list, 3);
        left_at = now;
        changed(LIST);
    } else if (open == &child && key == OK) {
        place(&inner, 0);
        changed(INNER_SCREEN);
    } else if (open == &list && key == BACK) {
        place(&page, 2);
        changed(PAGE);
    } else if (open == &rail && key == DOWN && stock.set_up.opens_ms) {
        menu_open = 0;
        ui_mode[PENDING] = SET_UP;
        later(MODE, stock.set_up.pending_ms, 0, 0, 0);
    } else if (key == UP || key == DOWN) {
        place(open, key == DOWN ? cursor + 1 : cursor - 1);
        changed(wanted);
    } else if (open == &page && key == LEFT) {
        place(&rail, 0);
        changed(RAIL);
    } else if (open == &rail && key == RIGHT) {
        place(&page, 0);
        changed(PAGE);
    } else if (open == &page && key == OK && cursor == 2) {
        place(&list, 0);
        changed(LIST);
    } else {
        assert(open == &list && key == OK && cursor == 3 && !ok_on_the_row);
        ok_on_the_row = 1;
        last_ok_at = now;
        if (stock.drops_last_ok) return;
        if (stock.opens == FOCUS_AREA) {
            menu_open = 0;
            ui_machine_states[KEYS] = FOCUS_AREA_KEYS;
            changed(FRAME);
            return;
        }
        if (stock.opens == OVER_THE_LIVE_IMAGE) {
            menu_open = 0;
            ui_mode[0] = REC;
            ui_machine_states[KEYS] = ADJUSTMENT_KEYS;
            changed(ROW_SCREEN);
            return;
        }
        if (stock.opens == A_QUESTION) *over_the_list() = QUESTION;
        if (stock.opens == INFORMATION) *over_the_list() = INFORMATION_UP;
        if (stock.opens_a_table) place(&child, 0);
        changed(ROW_SCREEN);
    }
}

/* The hand-over is still at work: a key of its is on the way, or it reads stock's menu again in a moment (its other
 * timer is the limit of the whole). */
static int running(void)
{
    for (unsigned int i = 0; i < sizeof(events) / sizeof(events[0]); ++i)
        if (events[i].kind == KEY_DOWN || events[i].kind == KEY_UP || events[i].kind == POST ||
            (events[i].kind == TIMER && events[i].key < 1000)) return 1;
    return 0;
}

/* The key is due: 1 when the hand-over takes it back. */
static int key_due(void)
{
    int (*check)(void) = key_check, taken_back;
    key_check = 0;
    in_check = 1;
    taken_back = check && !check();
    in_check = 0;
    if (!taken_back) return 0;
    ++untyped;
    for (unsigned int i = 0; i < sizeof(events) / sizeof(events[0]); ++i)
        if (events[i].kind == KEY_UP) events[i].kind = NOTHING;
    return 1;
}

static unsigned int typed_before, kept_before; /* when it left */
static unsigned int leaves_at; /* the camera leaves for a mode of its own (a computer on the USB cable): ms after the start, 0 never */

/* A press of the camera's own, as the root's key filter has it (xt3_root.c). */
static void camera_press(unsigned int key)
{
    ++camera_keys_down;
    if (page_up) { /* the Focal page's: a half-press closes it, and DISP/BACK, drawn or not */
        if (Focalized_inputOnlyMoves(key, X70_MENU_KEY_PRESS) && Focalized_xt3StockPageUnseen()) {
            ++kept;
            return;
        }
        if (shown != FOCAL && key != S1) ++pressed_unseen;
        if (key != S1 && key != BACK) return;
        page_up = 0, page_frame = 0;
        changed(SHOOTING);
        return;
    }
    if (Focalized_xt3StockWayBackKey(key, X70_MENU_KEY_PRESS, Focalized_inputOnlyMoves(key, X70_MENU_KEY_PRESS))) {
        ++kept;
        return;
    }
    (void)Focalized_xt3StockHandoffPress(key); /* stock's either way */
    if (key == PLAY) {
        menu_open = 0;
        ui_machine_states[KEYS] = SHOOTING_KEYS;
        ui_mode[PENDING] = PLAYBACK;
        changed(SHOOTING);
        return;
    }
    if (key == OK && !menu_open && ui_mode[0] == REC && !ui_mode[PENDING] && !Focalized_xt3StockNeedsOk()) {
        page_opens(); /* on its first tab */
        ++opened_fresh;
        return;
    }
    if ((ui_mode[0] != REC && ui_mode[0] != SET_UP) || ui_mode[PENDING] == OFF) return; /* no key does anything there */
    stock_takes(key);
}

/* MENU/OK on a Focal row, then `seconds` of camera time. */
static void hand_over(unsigned int seconds)
{
    memset(events, 0, sizeof(events));
    menu_open = 0;
    ui_mode[0] = REC, ui_mode[PENDING] = 0;
    place(0, 0);
    now += 100000;
    pressed_unseen = 0;
    redraws = reopened = ok_on_the_row = last_ok_at = over_at = taken = dropped = 0;
    typed = pressed = posts_refused = timers_refused = rings = untyped = 0;
    left_at = back_at = kept = flashes = display_changes = camera_keys_down = opened_fresh = 0;
    memset((void *)ui_machine_states, 0, sizeof(ui_machine_states));
    ui_machine_states[KEYS] = SHOOTING_KEYS;
    memset(ui_outstanding_requests, 0, sizeof(ui_outstanding_requests));
    shown = wanted = SHOOTING;
    page_up = 0, page_frame = 0;
    started = now;
    later(PRESENT, 30, 0, 0, 0); /* the Focal page closed: stock draws its shooting screen */
    if (stock.asked_ms) stock_asks(stock.asked_ms);
    if (stock.asks.ms) later(ASKS, stock.asks.at, 0, 0, 0);
    if (stock.camera_key.at) later(CAMERA_KEY, stock.camera_key.at, LEFT, 0, 0);
    if (stock.draws_at) later(PRESENT, stock.draws_at, 0, 0, 0);
    if (stock.off_at) later(POWER, stock.off_at, 0, 0, 0);
    for (unsigned int i = 0; i < sizeof(stock.keys) / sizeof(stock.keys[0]) && stock.keys[i].key; ++i) {
        later(PRESS, stock.keys[i].at, stock.keys[i].key, 0, 0);
        later(RELEASE, stock.keys[i].at + stock.keys[i].hold, stock.keys[i].key, 0, 0);
    }
    for (unsigned int i = 0; i < own_key_count; ++i) {
        later(PRESS, 2000 + 500 * i, own_keys[i], 0, 0);
        later(RELEASE, 2050 + 500 * i, own_keys[i], 0, 0);
    }
    Focalized_xt3StockHandoffStart(&route);
    for (; now - started < 1000 * seconds; ++now) {
        if (leaves_at && now - started == leaves_at) {
            enum { USB_CARD_READER = 8 };
            page_up = 0, page_frame = 0; /* the root closes the page */
            for (unsigned int i = 0; i < sizeof(events) / sizeof(events[0]); ++i) /* the change it was in is off */
                if (events[i].kind == MODE || events[i].kind == SET_UP_MENU || events[i].kind == SET_UP_LIST ||
                    events[i].kind == SHOOTING_MODE) events[i].kind = NOTHING;
            Focalized_xt3StockHandoffStop();
            ui_mode[0] = USB_CARD_READER, ui_mode[PENDING] = 0, menu_open = 0;
            typed_before = typed, kept_before = kept;
            present(SHOOTING);
            assert(shown != RING);
            changed(SHOOTING); /* that mode's screen, drawn behind what stock had begun */
        }
        for (unsigned int i = 0; i < sizeof(events) / sizeof(events[0]); ++i) {
            struct event event = events[i];
            if (!event.kind || event.at != now) continue;
            events[i].kind = NOTHING;
            if (event.kind == TIMER || event.kind == POST) event.callback();
            else if (event.kind == PRESENT) present(event.key ? (enum lcd)(event.key - 1u) : wanted);
            else if (event.kind == PAGE_DRAWN) {
                page_frame = page_up ? ++frames : 0;
                later(PRESENT, stock.page_shows_ms + 1, 0, 0, 0);
            }
            else if (event.kind == ANSWER) memset(ui_outstanding_requests, 0, sizeof(ui_outstanding_requests));
            else if (event.kind == MODE) {
                ui_mode[0] = SET_UP, ui_mode[PENDING] = 0;
                *over_the_list() = list_up();
                later(SET_UP_MENU, stock.set_up.opens_ms, 0, 0, 0);
            } else if (event.kind == SET_UP_MENU) {
                menu_open = 1;
                place(&rail, 1);
                changed(RAIL);
            } else if (event.kind == SET_UP_LIST) {
                ui_mode[0] = SET_UP, ui_mode[PENDING] = 0;
                *over_the_list() = list_up();
                menu_open = 1;
                place(&list, 3);
                left_at = now;
                changed(LIST);
            } else if (event.kind == CAMERA_KEY) {
                assert(!Focalized_xt3StockHandoffPress(event.key));
                if (!stock.camera_key.ignored) changed(wanted);
            } else if (event.kind == ASKS) {
                stock_asks(stock.asks.ms);
            } else if (event.kind == POWER) {
                ui_mode[PENDING] = OFF; /* stock is on its way off: it draws, and takes no key */
                changed(SHOOTING);
            } else if (event.kind == SHOOTING_MODE) {
                ui_mode[0] = REC, ui_mode[PENDING] = 0;
                changed(SHOOTING);
            } else if (event.kind == PRESS) {
                camera_press(event.key);
            } else if (event.kind == RELEASE) {
                --camera_keys_down;
                Focalized_xt3StockHandoffReleased(event.key);
            } else if ((event.kind == KEY_DOWN || event.kind == KEY_UP) && camera_keys_down && !key_is_down) {
                later(event.kind, 5, event.key, 0, 0); /* lib/menu waits until the camera's keys are up */
            } else if (event.kind == KEY_DOWN && key_due()) {
                /* went back untyped, with its release */
            } else if (event.kind == KEY_DOWN) {
                ++xpp_menu_injected_keys;
                key_is_down = 1;
                assert(!Focalized_xt3StockWayBackKey(event.key, X70_MENU_KEY_PRESS, 1));
                assert(Focalized_xt3StockHandoffPress(event.key) || ui_machine_states[KEYS] == FOCUS_AREA_KEYS);
                if (stock.late_key && ++pressed == stock.late_key) later(LATE_KEY, stock.late_ms, event.key, 0, 0);
                else stock_takes(event.key);
            } else if (event.kind == LATE_KEY) {
                stock_takes(event.key);
            } else {
                ++xpp_menu_injected_keys;
                key_is_down = 0;
                Focalized_xt3StockHandoffReleased(event.key);
            }
        }
        if (running()) over_at = now - started;
    }
}

static void quick_stock(void)
{
    memset(&stock, 0, sizeof(stock));
    stock.first_present_ms = 60, stock.presents = 1;
}

/* What the hand-over does when a post to the UI task, a timer or a key is refused: the ring always goes, and nothing of
 * the hand-over's runs on. */
static void refusals(void)
{
    /* One post is refused: the first read's, and one on the way. The walk goes on. */
    quick_stock();
    stock.no_posts.ms = 1;
    hand_over(30);
    assert(posts_refused == 1 && ok_on_the_row && typed == 8 && shown == ROW_SCREEN && over_at < 4000);
    quick_stock();
    stock.one_post_at = 700;
    hand_over(30);
    assert(posts_refused == 1 && ok_on_the_row && typed == 8 && shown == ROW_SCREEN && over_at < 4000);

    /* Every post for 3 s: it goes on afterwards. */
    quick_stock();
    stock.no_posts.at = 700, stock.no_posts.ms = 3000;
    hand_over(30);
    printf("no post for 3 s: %u refused, over at %u ms\n", posts_refused, over_at);
    assert(posts_refused >= 29 && ok_on_the_row && typed == 8 && shown == ROW_SCREEN && over_at < 7000);

    /* The post that ends a hand-over after 20 s, refused once and for 3 s. */
    quick_stock();
    stock.key_held = 1, stock.one_post_at = 19500;
    hand_over(30);
    assert(posts_refused == 1 && rings && reopened == 1 && shown == FOCAL && over_at >= 20000 && over_at < 20200);
    quick_stock();
    stock.key_held = 1, stock.no_posts.at = 19500, stock.no_posts.ms = 3000;
    hand_over(30);
    printf("no post for 3 s at the limit: %u refused, over at %u ms\n", posts_refused, over_at);
    assert(posts_refused >= 25 && rings && reopened == 1 && shown == FOCAL && over_at >= 22500 && over_at < 22700);

    /* No timer at the start: no key, no ring, the Focal page is back. */
    quick_stock();
    stock.no_timers.ms = 60000;
    hand_over(30);
    assert(timers_refused && !typed && !rings && reopened == 1 && shown == FOCAL && over_at < 10);

    /* None on the way: the hand-over gives up there, and stock's menu page is drawn without the ring. */
    quick_stock();
    stock.no_timers.at = 300, stock.no_timers.ms = 60000;
    hand_over(30);
    assert(timers_refused && rings && menu_open && !ok_on_the_row && redraws == 1 && shown == PAGE && over_at < 1000);

    /* Neither a post nor a timer for a read, on the way: the 20 s end it. */
    quick_stock();
    stock.no_posts.at = stock.no_timers.at = 150, stock.no_posts.ms = stock.no_timers.ms = 100;
    hand_over(30);
    assert(posts_refused == 1 && timers_refused == 1 && rings && redraws == 1 && shown == PAGE);

    /* Neither for the end after 20 s: the ring goes with stock's next present, and a key of the camera's is stock's. */
    quick_stock();
    stock.key_held = 1;
    stock.no_posts.at = stock.no_timers.at = 19500, stock.no_posts.ms = stock.no_timers.ms = 60000;
    stock.draws_at = 21000, stock.camera_key.at = 22000, stock.camera_key.ignored = 1;
    hand_over(30);
    assert(posts_refused && timers_refused && rings && !reopened && shown == SHOOTING);

    /* No room for a key: the first one, and one on stock's menu page. */
    quick_stock();
    stock.no_room_for_key = 1;
    hand_over(30);
    assert(typed == 1 && reopened == 1 && shown == FOCAL && over_at < 1000);
    quick_stock();
    stock.no_room_for_key = 3;
    hand_over(30);
    assert(typed == 3 && rings && redraws == 1 && shown == PAGE && over_at < 2000);

    /* A key of the camera's: nothing more is typed. Stock draws after it, or takes no notice of it. */
    quick_stock();
    stock.camera_key.at = 700;
    hand_over(30);
    assert(rings && !ok_on_the_row && !redraws && !reopened && shown == PAGE && over_at < 1000);
    quick_stock();
    stock.camera_key.at = 700, stock.camera_key.ignored = 1;
    hand_over(30);
    printf("a key of the camera's that stock ignores: at 700 ms, over at %u ms\n", over_at);
    assert(rings && !ok_on_the_row && redraws == 1 && shown == PAGE && over_at < 2000);
    quick_stock();
    stock.key_held = 1, stock.camera_key.at = 700, stock.camera_key.ignored = 1;
    hand_over(30);
    assert(rings && reopened == 1 && shown == FOCAL && over_at < 2000);
}

/* A route to a command, FORMAT's slot: stock takes any one key 1 s to 9 s late, longer than a key of an ordinary walk
 * waits before it is typed again. No key is typed twice, so nothing arrives after the OK that opens stock's question
 * (stock_takes asserts it), whether the walk came that far or gave up on the way. */
static void slow_with_a_command(void)
{
    unsigned int key, ms, reached = 0;
    route.command = 1;
    for (key = 1; key <= 8; ++key)
        for (ms = 1000; ms <= 9000; ms += 500) {
            quick_stock();
            stock.late_key = key, stock.late_ms = ms;
            hand_over(30);
            assert(typed <= 8 && taken == typed && ok_on_the_row == (typed == 8));
            assert(typed == 8 || typed == key);
            if (typed == key && key < 8) assert(over_at < 12200 && (redraws || reopened));
            reached += ok_on_the_row;
        }
    printf("a late key on the way to a command: %u of %u walks reached it\n", reached, 8u * 17u);
    assert(reached);
    for (key = 1; key <= 8; ++key) { /* or it takes no notice of one */
        quick_stock();
        stock.late_key = key, stock.late_ms = 60000;
        hand_over(30);
        assert(typed == key && taken == key - 1 && !ok_on_the_row);
    }
    /* A key that went back untyped was never typed: it goes out again once stock's request is answered. */
    memset(&stock, 0, sizeof(stock));
    stock.first_present_ms = 400, stock.presents = 3, stock.answer_ms = 80, stock.asks.ms = 90;
    for (unsigned int at = 10; at < 3000; at += 10) {
        stock.asks.at = at;
        hand_over(30);
        assert(ok_on_the_row == 1 && shown == ROW_SCREEN && taken == 8 && !dropped && !reopened);
    }
    route.command = 0;
}

/* The row's screen is a table of its own, up about 0.8 s after the start of a 2.2 s walk. */
static void on_the_screen(void)
{
    quick_stock();
    stock.first_present_ms = 230;
    stock.opens_a_table = 1;
    stock.page_draws_ms = 400;
}
static void press_at(unsigned int index, unsigned int at, unsigned int key, unsigned int hold)
{
    stock.keys[index].at = at, stock.keys[index].key = key, stock.keys[index].hold = hold;
}
/* The page is back, stock's menu was never seen, and no key of the way reached the shooting screen. */
static void page_is_back(const char *what, unsigned int within)
{
    printf("%s: back after %u ms, %u kept\n", what, back_at - left_at, kept);
    assert(ok_on_the_row && reopened == 1 && reopened_as_left && shown == FOCAL && !menu_open && !opened_fresh);
    assert(back_at - left_at <= within && !flashes && !display_changes && !redraws && !pressed_unseen);
}

static void way_back(void)
{
    /* DISP/BACK once: short, and held until stock has drawn its list. */
    on_the_screen();
    press_at(0, 5000, BACK, 100);
    hand_over(20);
    page_is_back("DISP/BACK", 800);
    press_at(0, 5000, BACK, 700);
    hand_over(20);
    page_is_back("DISP/BACK held", 1400);

    /* At once, while the hand-over still sees its ring off the screen: stock draws its list before that has ended, or
     * later, and may not draw again; or so late that its menu is shut and the Focal page open. */
    for (unsigned int draws = 20; draws <= 620; draws += 40) {
        on_the_screen();
        stock.first_present_ms = draws;
        hand_over(10);
        for (unsigned int ok_at = last_ok_at - started, gap = 60; gap < 600; gap += 10) {
            press_at(0, ok_at + gap, BACK, 50 + gap % 60);
            hand_over(10);
            if (reopened != 1 || flashes)
                printf("drawn after %u ms, key %u ms after the last OK: reopened %u, list seen %u\n", draws, gap, reopened, flashes);
            page_is_back("DISP/BACK at once", 1200);
        }
    }

    /* A step inside stock's screen first. */
    on_the_screen();
    press_at(0, 5000, OK, 100), press_at(1, 6000, BACK, 100);
    hand_over(10);
    assert(shown == ROW_SCREEN && !reopened);
    press_at(2, 7000, BACK, 100);
    hand_over(20);
    page_is_back("two steps", 800);

    /* DISP/BACK twice, MENU/OK after it, and an arrow, before stock has drawn its list and after. */
    for (unsigned int gap = 60; gap < 500; gap += 20) {
        static const unsigned int second[] = {BACK, OK, DOWN};
        on_the_screen();
        press_at(0, 5000, BACK, 50), press_at(1, 5000 + gap, second[gap / 20 % 3], 50);
        hand_over(20);
        page_is_back("two keys", 1200);
    }

    /* The focus stick pushed diagonally after it, a key no page binds: on the shooting screen between stock's menu and the
     * page it opened FOCUS AREA and moved the frame. */
    for (unsigned int gap = 60; gap < 1000; gap += 10) {
        on_the_screen();
        stock.stick = 1, stock.page_shows_ms = 300;
        press_at(0, 5000, BACK, 50), press_at(1, 5000 + gap, DIAGONAL, 50);
        hand_over(20);
        if (ui_machine_states[KEYS] != SHOOTING_KEYS) printf("a diagonal %u ms after DISP/BACK opened FOCUS AREA\n", gap);
        assert(ui_machine_states[KEYS] == SHOOTING_KEYS);
        page_is_back("a diagonal", 1200);
    }

    /* The same, up to the page's picture: it opens after 0.35 s, has a frame after 0.75 s and is on the LCD after
     * 1.03 s. A second key before that is not the page's. */
    for (unsigned int gap = 60; gap < 1000; gap += 10) {
        static const unsigned int second[] = {BACK, OK, DOWN};
        for (unsigned int key = 0; key < 3; ++key) {
            on_the_screen();
            stock.presents = 1, stock.page_shows_ms = 300;
            press_at(0, 5000, BACK, 50), press_at(1, 5000 + gap, second[key], 50);
            hand_over(20);
            if (pressed_unseen || shown != FOCAL) printf("key %u, %u ms after DISP/BACK: %u unseen\n", second[key], gap, pressed_unseen);
            page_is_back("a key on the page not on the LCD yet", 1200);
        }
    }

    /* From SET UP: stock takes its time back to the shooting screen. */
    on_the_screen();
    stock.set_up.pending_ms = 900, stock.set_up.opens_ms = 1500, stock.leaves_set_up_ms = 1500;
    press_at(0, 9000, BACK, 100);
    hand_over(20);
    page_is_back("SET UP", 3000);

    /* A SET UP row whose screen lies over the live image, in the shooting screen's mode. MENU/OK stores there. */
    for (unsigned int i = 0; i < 2; ++i) {
        quick_stock();
        stock.opens = OVER_THE_LIVE_IMAGE;
        stock.set_up.pending_ms = 900, stock.set_up.opens_ms = 1500, stock.leaves_set_up_ms = 1500;
        press_at(0, 9000, DOWN, 100), press_at(1, 9500, i ? OK : BACK, 100);
        hand_over(20);
        page_is_back(i ? "over the live image, MENU/OK" : "over the live image", 3000);
    }

    /* A question over the list leaves the list the open table. */
    quick_stock();
    stock.opens = A_QUESTION;
    press_at(0, 5000, BACK, 100);
    hand_over(20);
    page_is_back("a question", 800);

    /* The same in SET UP: a question, and INFORMATION, which MENU/OK closes as well. */
    for (unsigned int i = 0; i < 3; ++i) {
        quick_stock();
        stock.opens = i ? INFORMATION : A_QUESTION;
        stock.set_up.pending_ms = 900, stock.set_up.opens_ms = 1500, stock.leaves_set_up_ms = 1500;
        press_at(0, 9000, i == 2 ? OK : BACK, 100);
        hand_over(20);
        page_is_back(i == 2 ? "INFORMATION, MENU/OK" : i ? "INFORMATION, DISP/BACK" : "a question in SET UP", 3000);
    }

    /* FOCUS AREA: MENU/OK is stock's and leads back; DISP/BACK stays on the screen. */
    quick_stock();
    stock.opens = FOCUS_AREA;
    press_at(0, 5000, BACK, 100);
    hand_over(20);
#if FOCAL_XT3_FOCUS_AREA_BACK_LEAVES
    page_is_back("DISP/BACK in FOCUS AREA", 300);
    return;
#endif
    assert(shown == FRAME && !reopened && !kept);
    press_at(1, 6000, OK, 100);
    hand_over(20);
    page_is_back("FOCUS AREA", 300);
    press_at(1, 6000, S1, 500), press_at(2, 7000, OK, 100);
    hand_over(20);
    assert(!reopened && !kept && opened_fresh == 1 && !redraws);

    /* The stick opened FOCUS AREA on the shooting screen: one MENU/OK, for stock and for the page. */
    press_at(1, 6000, S1, 500), press_at(2, 7000, LEFT, 100), press_at(3, 8000, OK, 100);
    stock.stick = 1;
    hand_over(20);
    assert(reopened == 1 && !reopened_as_left && !opened_fresh && !kept && shown == FOCAL && ui_machine_states[KEYS] == SHOOTING_KEYS);

    /* The half-press on the row's screen, and on the way back; PLAY; the camera is switched off. */
    on_the_screen();
    press_at(0, 5000, S1, 500), press_at(1, 6000, OK, 100);
    hand_over(20);
    assert(!reopened && !kept && opened_fresh == 1 && !redraws);
    for (unsigned int gap = 60; gap < 1000; gap += 20) { /* the page is open from about 200 ms on, and drawn at 700 ms */
        on_the_screen();
        press_at(0, 5000, BACK, 50), press_at(1, 5000 + gap, S1, 500);
        hand_over(20);
        assert(shown == (page_up ? FOCAL : SHOOTING) && !menu_open && !display_changes && over_at < 7000);
        assert(!flashes || !reopened); /* let go before: stock's own way out of its list */
        press_at(1, 5000 + gap, PLAY, 50);
        hand_over(20);
        assert(shown == (page_up ? FOCAL : SHOOTING) && !menu_open && !display_changes && over_at < 7000);
        assert(!flashes || !reopened); /* let go before: stock's own way out of its list */
    }
    /* AUTO POWER OFF: the next mode is set, stock stays in its shooting mode and takes no key. A page that is open by
     * then stays until the mode changes. */
    for (unsigned int gap = 10; gap < 1000; gap += 10) {
        on_the_screen();
        press_at(0, 5000, BACK, 50), press_at(1, 9000, DOWN, 50);
        stock.off_at = 5000 + gap;
        hand_over(20);
        assert(shown == (page_up ? FOCAL : SHOOTING) && !kept && !display_changes && over_at < 7000);
        assert(gap >= 250 || !reopened);
    }
    /* A computer on the USB cable, on the row's screen and at any time of the way back, from the shooting mode's menu and
     * from SET UP: the ring is off that mode's first picture, nothing is typed there, the page does not come (back), and
     * the keys are stock's. */
    for (unsigned int set_up = 0; set_up < 2; ++set_up) {
        on_the_screen();
        if (set_up) stock.set_up.pending_ms = 900, stock.set_up.opens_ms = 1500, stock.leaves_set_up_ms = 1500;
        press_at(0, 9000, BACK, 50), press_at(1, 14000, BACK, 50), press_at(2, 15000, DOWN, 50);
        for (leaves_at = 8800; leaves_at < 12000; leaves_at += 10) {
            hand_over(20);
            assert(!ring_visible() && shown == SHOOTING && !page_up && typed == typed_before && kept == kept_before);
            assert(over_at <= leaves_at + 200);
        }
        leaves_at = 0;
    }

    /* The page never has a frame: the ring goes with stock's first present after the 4 s. */
    on_the_screen();
    press_at(0, 5000, BACK, 100);
    stock.page_never_draws = 1, stock.draws_at = 9600;
    hand_over(9);
    assert(reopened && shown == RING);
    hand_over(20);
    assert(reopened && shown != RING);

    /* Stock takes no key any more: the ring goes after 4 s, stock's list is drawn, and the camera's keys are stock's. */
    on_the_screen();
    press_at(0, 5000, BACK, 100), press_at(1, 7000, DOWN, 100), press_at(2, 12000, S1, 100);
    stock.ignores_keys_from = 5050;
    hand_over(11);
    printf("stock ignores the BACK: %u typed, over at %u ms, %u kept\n", typed, over_at, kept);
    assert(typed == 9 && kept == 1 && !reopened && menu_open && redraws == 1 && shown == LIST && over_at < 9300);
    hand_over(20);
    assert(kept == 1 && dropped >= 2);
    /* In SET UP, whose way takes seconds: after 15 s, and a half-press ends it at once. */
    on_the_screen();
    stock.set_up.pending_ms = 900, stock.set_up.opens_ms = 1500, stock.leaves_set_up_ms = 1500;
    press_at(0, 9000, BACK, 100);
    stock.ignores_keys_from = 9050;
    hand_over(30);
    printf("in SET UP: over at %u ms\n", over_at);
    assert(!reopened && menu_open && redraws == 1 && shown == LIST && over_at > 23500 && over_at < 24300);
    press_at(1, 11000, S1, 100);
    hand_over(30);
    assert(!reopened && menu_open && shown == LIST && over_at < 12200);

    /* No room for the BACK, no timer for the way back, no timer or no post in the middle of it: stock's list, at once or
     * after the 4 s, or the page. */
    on_the_screen();
    press_at(0, 5000, BACK, 100);
    stock.no_room_for_key = 9;
    hand_over(20);
    assert(!reopened && menu_open && redraws == 1 && shown == LIST && over_at < 5500);
    stock.no_room_for_key = 0;
    for (unsigned int at = 4900; at < 6000; at += 20) {
        stock.no_timers.at = at, stock.no_timers.ms = 60000, stock.no_posts.ms = 0;
        hand_over(20);
        assert(reopened ? shown == FOCAL : shown == LIST || shown == PAGE || shown == SHOOTING);
        assert(!display_changes && over_at < 9500);
        stock.no_posts.at = at, stock.no_posts.ms = 1000, stock.no_timers.ms = 0;
        hand_over(20);
        assert(reopened == 1 ? shown == FOCAL : shown == LIST);
        assert(!display_changes && over_at < 9500);
    }

    /* The same row opened by the camera's own keys in stock's own menu: DISP/BACK shows stock's list. A key of the
     * camera's stopped a hand-over there, and one before it had been on the row's screen. */
    on_the_screen();
    press_at(0, 5000, S1, 100);
    hand_over(8);
    assert(!reopened && !menu_open);
    memset(stock.keys, 0, sizeof(stock.keys));
    {
        static const unsigned int keys[] = {RIGHT, DOWN, DOWN, OK, DOWN, DOWN, DOWN, OK, BACK};
        stock.camera_key.at = 0;
        press_at(0, 700, LEFT, 50);
        own_keys = keys, own_key_count = sizeof(keys) / sizeof(keys[0]);
        hand_over(20);
        own_key_count = 0;
    }
    assert(ok_on_the_row && left_at && flashes && !kept && !reopened && menu_open && shown == LIST);
}

/* FOCUS AREA and COLOR ADJUSTMENT are up while stock's key machine says so, on the shooting screen with stock's menu shut. */
static void focus_area(void)
{
    static const unsigned short states[] = {SHOOTING_KEYS, FOCUS_AREA_KEYS, FOCUS_AREA_MOVIE_KEYS, ADJUSTMENT_KEYS, MENU_KEYS};
    for (unsigned int i = 0; i < sizeof(states) / sizeof(states[0]); ++i) {
        ui_machine_states[KEYS] = states[i];
        menu_open = 0, ui_mode[0] = REC;
        assert(Focalized_xt3StockFocusArea() == (i == 1 || i == 2));
        assert(Focalized_xt3StockNeedsOk() == (i >= 1 && i <= 3));
        menu_open = 1;
        assert(!Focalized_xt3StockFocusArea() && !Focalized_xt3StockNeedsOk());
        menu_open = 0, ui_mode[0] = SET_UP;
        assert(!Focalized_xt3StockFocusArea() && !Focalized_xt3StockNeedsOk());
    }
    ui_mode[0] = REC;
}

int main(void)
{
    /* CUSTOM 1: the row's screen opens and the menu state does not move. The hand-over is over with stock's first
     * present after the last key, and stock's screen is left alone. */
    memset(&stock, 0, sizeof(stock));
    stock.first_present_ms = 400, stock.presents = 3;
    hand_over(30);
    assert(ok_on_the_row && shown == ROW_SCREEN);
    assert(!redraws && !reopened);
    printf("CUSTOM 1: last key at %u ms, over at %u ms\n", last_ok_at - started, over_at);
    assert(over_at < last_ok_at - started + 1000);

    /* The same, stock drawing the row's screen late but within the time a key has. */
    stock.first_present_ms = 1500, stock.presents = 1;
    hand_over(30);
    assert(ok_on_the_row && shown == ROW_SCREEN && !redraws && !reopened);

    /* An ordinary row: a table of its own opens. */
    stock.first_present_ms = 400, stock.presents = 3, stock.opens_a_table = 1;
    hand_over(30);
    assert(ok_on_the_row && shown == ROW_SCREEN && !redraws && !reopened);

    /* Opening stock's menu makes a request that is answered after 600 ms, and stock drops every key until then. The next
     * key waits for the answer: the walk is its eight keys, none of them typed twice (a dropped one comes again 4 s
     * later). */
    memset(&stock, 0, sizeof(stock));
    stock.first_present_ms = 400, stock.presents = 3, stock.answer_ms = 600;
    hand_over(30);
    printf("a request for 600 ms: %u keys taken, %u dropped, over at %u ms\n", taken, dropped, over_at);
    assert(ok_on_the_row && shown == ROW_SCREEN && !redraws && !reopened);
    assert(taken == 8 && !dropped && over_at < 4000);

    /* The same with a request outstanding when the hand-over starts: the first MENU/OK waits too. */
    stock.asked_ms = 600;
    hand_over(30);
    printf("one at the start too: %u keys taken, %u dropped, over at %u ms\n", taken, dropped, over_at);
    assert(ok_on_the_row && shown == ROW_SCREEN && !redraws && !reopened);
    assert(taken == 8 && !dropped && over_at < 4000);

    /* Stock makes one between the read that chose the first MENU/OK and the key itself, as on a camera (X-S10 3.11,
     * 2026-12-26: within 8 ms, answered inside 100 ms): the key goes back and comes again once it is answered. */
    memset(&stock, 0, sizeof(stock));
    stock.first_present_ms = 400, stock.presents = 3, stock.answer_ms = 80;
    stock.asks.at = 10, stock.asks.ms = 90;
    hand_over(30);
    printf("one just before the first key: %u keys taken, %u dropped, %u went back, over at %u ms\n", taken, dropped, untyped, over_at);
    assert(ok_on_the_row && shown == ROW_SCREEN && !redraws && !reopened);
    assert(taken == 8 && !dropped && untyped == 1 && over_at < 4000);

    /* The same before a key on the way, and before the last OK: the ring is still on the screen while it waits. */
    for (unsigned int at = 100; at < 3000; at += 10) {
        stock.asks.at = at;
        hand_over(30);
        assert(ok_on_the_row && shown == ROW_SCREEN && !redraws && !reopened);
        assert(taken == 8 && !dropped && untyped <= 1 && over_at < 4000);
    }

    /* It goes back and there is no timer for the next read: the 20 s end the hand-over. */
    stock.asks.at = 10;
    stock.no_timers.at = 5, stock.no_timers.ms = 60;
    hand_over(30);
    assert(untyped == 1 && timers_refused == 1 && !taken && !dropped && reopened == 1 && over_at <= 20100);
    memset(&stock, 0, sizeof(stock));
    stock.first_present_ms = 400, stock.presents = 3, stock.answer_ms = 600;

    /* One that is never answered: MENU/OK is typed after 4 s, as every key is, and the hand-over ends after 20 s. */
    stock.asked_ms = 60000;
    hand_over(30);
    assert(!menu_open && !taken && dropped && dropped <= 5 && !redraws && reopened == 1 && over_at <= 20100);

    /* The rail's step onto SET UP: stock shuts its menu, has REC's mode with SET UP's pending for a while, and opens
     * the menu again some time after the mode changed (X-T4 2.12 emulator, 2026-12-25). Nothing is typed until then,
     * a MENU/OK for a shut menu least of all, and the walk goes on however long it takes within its 20 s. */
    memset(&stock, 0, sizeof(stock));
    stock.first_present_ms = 60, stock.presents = 1, stock.set_up.pending_ms = 900, stock.set_up.opens_ms = 1500;
    hand_over(30);
    printf("SET UP after 2.4 s: %u keys typed, over at %u ms\n", typed, over_at);
    assert(ok_on_the_row && typed == 10 && shown == ROW_SCREEN && !redraws && !reopened);
    stock.set_up.opens_ms = 6000;
    hand_over(30);
    printf("SET UP after 6.9 s: %u keys typed, over at %u ms\n", typed, over_at);
    assert(ok_on_the_row && typed == 10 && shown == ROW_SCREEN && !redraws && !reopened && over_at < 20000);

    /* SET UP's menu never opens: 20 s end it. */
    stock.set_up.opens_ms = 60000;
    hand_over(30);
    assert(!ok_on_the_row && !menu_open && !reopened && over_at <= 20100); /* no Focal page in SET UP's mode */

    /* Stock drops the last MENU/OK. A present of the list was still to come: the ring is off, nothing is asked. */
    memset(&stock, 0, sizeof(stock));
    stock.first_present_ms = 400, stock.presents = 3, stock.drops_last_ok = 1;
    hand_over(30);
    assert(ok_on_the_row && shown == LIST && !redraws && !reopened);

    /* Stock drops it and presents nothing more: the ring is taken off the list by asking stock to draw. */
    stock.first_present_ms = 50, stock.presents = 1;
    hand_over(30);
    assert(ok_on_the_row && shown == LIST && redraws == 1 && !reopened);
    assert(over_at < 20000);

    /* Nothing is typed (a key of the camera's is held), and stock ignoring every key: 20 s, then the Focal page. */
    memset(&stock, 0, sizeof(stock));
    stock.key_held = 1;
    hand_over(30);
    assert(!menu_open && !redraws && reopened == 1);
    memset(&stock, 0, sizeof(stock));
    stock.ignores_every_key = 1;
    hand_over(30);
    assert(!menu_open && !redraws && reopened == 1 && over_at <= 20100);

    /* The camera leaves for a mode no row is in while the walk is on, at any time of it: the ring is off that mode's
     * first picture, no key is typed there and Focal's page does not come back. */
    quick_stock();
    for (leaves_at = 10; leaves_at < 2000; leaves_at += 10) {
        hand_over(30);
        assert(!ring_visible() && !redraws && !reopened && over_at <= leaves_at + 200);
    }
    leaves_at = 0;
    refusals();
    slow_with_a_command();
    focus_area();
    way_back();
    puts("xp4 stock hand-over: passed");
    return 0;
}
