/* lib/menu on the X-Processor Pro 2.11: x70_menu_post, a bounded queue of callbacks that
 * run on the native `ui` task. Contract: ../include/x70_menu.h ("Post one callback to the
 * UI task"); this body's transport and limits: README.md ("Posting to the UI task").
 *
 * The queue is the X70's (post.c): 16 slots, a generation per slot, published with a
 * compare-and-swap so producers on any ThreadX thread may post. The transport differs:
 * a post sends the private UI event code XPP_MENU_POST_CODE through stock
 * ui_post_message (the call every key and system event takes to the `ui` queue), and
 * the `ui` task's event step ui_next_event, hooked here, runs the callback and answers
 * nonzero, so the `ui` loop clears the event and routes nothing. The same step consumes
 * events registered key filters take (input.c, in REC, PLAY and the set-up modes) and
 * MENU/OK and RIGHT on a row whose item has .activate when it says so (menu_entries.c,
 * xpp_menu_entries_key). Every other event passes through: the hook calls stock and
 * returns its result unchanged. */
#include "x70_menu.h"
#include "fm_input.h"
#include "fm_hook.h"
#include "fm_elapsed.h"
#include "xpp_settings.h"
#include "xpp_stock_ui.h"
#include "gen/menu_target.generated.h"

/* Posting is valid on threads without the VFP context enabled or saved. */
#if defined(__arm__) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif

struct xpp_menu_item;

/* lib/menu's deferred redraw request is an X70 mechanism: on this body stock
 * re-reads a list row's shown value when its choice popup closes. Shared
 * choice callbacks may still ask; there is nothing to queue. */
int x70_menu_redraw_after_choice_close(const struct xpp_menu_item *item)
{
    (void)item;
    return 0;
}

/* Unnamed in the body's 744 UI event names (0x6005..0x6fff are free); below 0x9000 so
 * ui_enqueue_message sends it to the `ui` queue in every state, and >= 0x6000 so
 * ui_next_event's key split leaves it alone. */
#define XPP_MENU_POST_CODE 0x6100u
#define POST_SLOTS 16
#define GENERATION_MASK ((1u << 24) - 1)

/* ui_post_message's argument: code, argument and a payload stock always copies, the whole
 * entry being the target's ui_message_size (xpp_stock_ui.h). */
struct ui_message { unsigned int code, argument; unsigned char payload[MENU_UI_MESSAGE_SIZE - 8]; };
_Static_assert(MENU_UI_MESSAGE_SIZE >= 8 && MENU_UI_MESSAGE_SIZE % 4 == 0, "ui_message_size");
extern int ui_post_message(const struct ui_message *message);

int xpp_stock_ui_post(unsigned int code, unsigned int argument)
{
    struct ui_message message = {0};
    message.code = code;
    message.argument = argument;
    return ui_post_message(&message);
}
/* The `ui` event block ui_next_event fills: code, argument, key flags, payload. */
struct ui_event { unsigned int code, argument; unsigned short flags; };
/* lib/menu/navigation: a native route advances from the events stock received. */
extern void xpp_menu_navigation_event(void) __attribute__((weak));
/* A body that holds refused posts defines this (lib/focal-host/xp4); it runs after the `ui` task
 * consumed an event, when stock's queue has room again, outside any post slot. */
extern void xpp_menu_post_drained(void) __attribute__((weak));

/* occupied: 0 free, 1 producer reservation, 2 published callback, 3 published callback whose event
 * stock refused (the `ui` queue was full): the `ui` task sends it again after its next event. */
struct posted { unsigned int occupied, generation; void (*callback)(void); };
static struct posted posted[POST_SLOTS];
static volatile unsigned int posts_unsent;      /* a slot holds occupied 3 */
/* Debug: posts that ui_post_message refused (sent again), callbacks run, stale codes dropped. */
volatile unsigned int xpp_menu_post_counts[3];

/* Half-press cancellation can post from an interrupt stack. A soft-float build has no NEON or VFP code to exclude,
 * and its compiler refuses the attribute. */
#if __GNUC__ >= 8 && !defined(__SOFTFP__)
__attribute__((target("general-regs-only")))
#endif
int x70_menu_post(void (*callback)(void))
{
    unsigned int slot, generation;
    struct posted *entry;
    if (!callback) return -22;
    for (slot = 0; slot < POST_SLOTS; ++slot)
        if (__sync_bool_compare_and_swap(&posted[slot].occupied, 0, 1)) break;
    if (slot == POST_SLOTS) return -16;
    entry = &posted[slot];
    generation = (entry->generation + 1) & GENERATION_MASK;
    entry->generation = generation;
    entry->callback = callback;
    __sync_synchronize();
    __sync_lock_test_and_set(&entry->occupied, 2);
    if (!xpp_stock_ui_post(XPP_MENU_POST_CODE, generation << 4 | slot)) return 0;
    /* The `ui` queue is full: the `ui` task is behind on its events. The callback stays queued
     * and its event is sent again from that task after its next event (posts_after_event), as
     * an injected key's is. A caller that took the refusal as an error lost its work for good:
     * the Focal runtime's frame step, refused once while the text keyboard first drew, ended
     * the runtime (X-S10 3.11, emulator, 2026-12-22). */
    ++xpp_menu_post_counts[0];
    __sync_lock_test_and_set(&entry->occupied, 3);
    __sync_lock_test_and_set(&posts_unsent, 1);
    return 0;
}

/* The `ui` task, after each event: send the events stock refused. One it refuses again waits for
 * the next event. */
static void posts_after_event(void)
{
    unsigned int slot;
    if (!__sync_lock_test_and_set(&posts_unsent, 0)) return;
    for (slot = 0; slot < POST_SLOTS; ++slot) {
        struct posted *entry = &posted[slot];
        if (!__sync_bool_compare_and_swap(&entry->occupied, 3, 2)) continue;
        if (!xpp_stock_ui_post(XPP_MENU_POST_CODE, entry->generation << 4 | slot)) continue;
        ++xpp_menu_post_counts[0];
        __sync_lock_test_and_set(&entry->occupied, 3);
        __sync_lock_test_and_set(&posts_unsent, 1);
    }
}

/* The X70 sleeps a tick after posting from its UILIB task; this body's producer returns
 * into its own loop, so a continuation is an ordinary post. */
int x70_menu_post_continuation(void (*callback)(void)) { return x70_menu_post(callback); }

int xpp_menu_post_pending(void (*callback)(void))
{
    unsigned int slot;
    if (!callback) return 0;
    /* Only this UI task removes published entries. Producers publish their
     * callback before occupied=2; acquire that publication before reading it. */
    for (slot = 0; slot < POST_SLOTS; ++slot)
        if (__atomic_load_n(&posted[slot].occupied, __ATOMIC_ACQUIRE) >= 2 &&
            posted[slot].callback == callback) return 1;
    return 0;
}

static void run_posted(unsigned int argument)
{
    struct posted *entry = &posted[argument & 15];
    void (*callback)(void);
    if (__sync_val_compare_and_swap(&entry->occupied, 2, 2) != 2 ||
        entry->generation != ((argument >> 4) & GENERATION_MASK)) { ++xpp_menu_post_counts[2]; return; }
    callback = entry->callback;
    entry->callback = 0;
    __sync_lock_release(&entry->occupied);
    ++xpp_menu_post_counts[1];
    callback();
}

/* x70_menu_redraw: the `ui` task's own screen request to uilib, sent again. From an idle
 * SET UP page it re-submits the page's rows once, page and cursor unchanged (graph
 * board). The request block holds the last screen ui asked for, so the send runs on
 * the `ui` task (a post) and only while a menu page is up (SETUP_REC/SETUP_PLAY):
 * elsewhere, such as the REC screen with a Q or Fn chooser, it is skipped and counted. */
extern volatile unsigned char ui_mode;
extern char ui_screen_request[];
extern void ui_screen_request_send(void *request);
enum { MODE_SETUP_REC = 5, MODE_SETUP_PLAY = 6 };
static volatile unsigned int redraw_pending;
/* Debug: redraws sent, redraws skipped outside a menu page. */
volatile unsigned int xpp_menu_redraw_counts[2];

#ifdef XPP_MENU_REC_MENU_OPEN
int xpp_menu_list_up(void);            /* menu_entries.c: this body's REC menu runs in ui mode REC */
static int menu_page_up(void) { return xpp_menu_list_up(); }
#else
static int menu_page_up(void) { return ui_mode == MODE_SETUP_REC || ui_mode == MODE_SETUP_PLAY; }
#endif

static void redraw_now(void)
{
    redraw_pending = 0;
    if (!menu_page_up()) { ++xpp_menu_redraw_counts[1]; return; }
    ++xpp_menu_redraw_counts[0];
    ui_screen_request_send(ui_screen_request);
}

/* One redraw at a time: requests made before it runs share it. */
void x70_menu_redraw(void)
{
    if (!menu_page_up()) { ++xpp_menu_redraw_counts[1]; return; }
    if (!__sync_bool_compare_and_swap(&redraw_pending, 0, 1)) return;
    if (x70_menu_post(redraw_now)) redraw_pending = 0;
}

void x70_menu_refresh(void) { x70_menu_redraw(); }

void ui_next_event_hook_stock(void);   /* defined by FM_HOOK_ENTRY_ARGS below */
int xpp_menu_entries_key(unsigned int *code, unsigned int flags);   /* menu_entries.c: rows' .activate */
int xpp_menu_input(unsigned int code, unsigned int argument, unsigned int flags);   /* input.c */
enum { MODE_REC = 3 };                 /* REC 3, PLAY 4, SETUP_REC 5, SETUP_PLAY 6 */

/* ui_next_event(block) -> 0 when an event was received into block. */
/* Key injection (lib/menu's dynamic pages close the menu with BACKs, XPP_MENU_DYN_EXIT; recipes' injected OK and LEFT):
 * xpp_menu_post_key(code) queues a press and a release of `code` (< 16). Each is delivered as its own private event
 * (XPP_MENU_POST_CODE with the argument KEY_MARK) that the ui_next_event hook turns, in the event block, into that key
 * event (argument 0, flags 0 then 0x800, as the camera's key events carry: emulator, 2026-11-10) and routes as a key:
 * the filters, the key step, then stock. Codes posted through ui_post_message as keys reached stock only in part
 * (emulator), so they are not.
 * Key lifetime: stock's REC menu takes one key at a time. It keeps every routed code in its held-key bitmap
 * (0x11a82d8, set and cleared by 0x149fba0) until that code's release, and drops DISP/BACK while UP/DOWN/LEFT/RIGHT
 * is held (0x14a21d4(0)); a lost release (KEEP: OK's press went as LEFT, its release as OK) left the I.Q. list deaf
 * to BACK until a half-press (emulator, 2026-11-11). So:
 * - an injected press is delivered only while none of the camera's keys is down, checked when its event is received,
 *   not when it was posted (a camera key pressed after the post still comes first); events received meanwhile route
 *   nothing and the press is posted again after the last camera key's release has been routed;
 * - an injected release is always delivered, and a queued press always keeps room for its release: a refused post
 *   (the ui queue full) is posted again at the next event, on the ui task, never waited for;
 * - a press is dropped with its release when the REC menu is no longer up when it is due, or after it waited
 *   XPP_MENU_KEY_DEFER_MS (target header) for the camera's keys;
 * - the dynamic EXIT's BACKs are a checked continuation (xpp_menu_post_exit): one press and release at a time, the
 *   next only after the menu moved (another open table, the menu still up), at most EXIT_STALLS events without a move.
 * ui task only. xpp_menu_post_key: 0 queued, -16 full. */
enum { KEY_MARK = 0xffffff0u, KEY_QUEUE = 8, KEY_RELEASE = 0x8000u, KEY_GIVEN_BACK = 0x4000u, EXIT_STALLS = 4 };
/* code | KEY_RELEASE for the release, code | KEY_GIVEN_BACK for a press that does not wait for the camera's keys
 * (xpp_menu_post_given_back_key), in delivery order */
static unsigned short key_queue[KEY_QUEUE];
static unsigned int key_head, key_tail;         /* key_head..key_tail: still to be delivered (a press is followed by its release) */
static int (*checked_press)(void);
static unsigned int checked_press_index;
static unsigned int marks_out;                  /* KEY_MARK events posted and not received yet */
static unsigned int real_keys_down;             /* bit n: the camera's key n is down (its release not received yet) */
/* Stock sends its USB cable as a key event: the press when the cable goes in, the release when it comes out. A target
 * that names the code (0: not located, it counts as a key) takes it out of real_keys_down: no finger is on it, and an
 * injected press would wait for as long as the cable is in. */
#ifndef XPP_MENU_USB_CABLE_KEY
#define XPP_MENU_USB_CABLE_KEY 0u
#endif
static unsigned int real_key_bit(unsigned int code)
{
    if (code && code < 16 && code != XPP_MENU_USB_CABLE_KEY) return 1u << code;
#ifdef XPP_MENU_STICK_EVENTS
    switch (code) {
    case XPP_MENU_STICK_UP: return 1u << 16;
    case XPP_MENU_STICK_RIGHT: return 1u << 17;
    case XPP_MENU_STICK_DOWN: return 1u << 18;
    case XPP_MENU_STICK_LEFT: return 1u << 19;
    case XPP_MENU_STICK_PUSH: return 1u << 20;
    }
#endif
    return 0;
}
static unsigned int exit_backs, exit_table, exit_stalls;   /* EXIT: BACKs still owed, the open table before the last */
volatile unsigned int xpp_menu_injected_keys;
/* Debug/tests: [0] refused posts (posted again), [1] presses dropped (menu closed or waited too long), [2] EXIT BACKs
 * sent, [3] EXITs stopped (the menu closed, did not move, or waited too long). */
volatile unsigned int xpp_menu_key_counts[4];
#ifdef XPP_MENU_REC_MENU_OPEN
unsigned int xpp_menu_exit_table(void);         /* menu_entries.c: the REC menu's open table, 0 when it is not up */
void xpp_menu_entries_event(void);              /* menu_entries.c: every event (the menu closed: release its pages) */
#ifdef XPP_MENU_POST_IN_SETUP
/* The body's REC menu switches to ui mode SETUP_REC/SETUP_PLAY on its SET UP tab, where
 * xpp_menu_exit_table() is 0 although the menu is up: keys are due there too. */
extern volatile unsigned char menu_open;
static int injection_due(void)
{
    return xpp_menu_exit_table() != 0 ||
        ((ui_mode == MODE_SETUP_REC || ui_mode == MODE_SETUP_PLAY) && menu_open);
}
#else
static int injection_due(void) { return xpp_menu_exit_table() != 0; }
#endif
#else
#ifdef XPP_MENU_DYNAMIC
#error "XPP_MENU_DYNAMIC needs XPP_MENU_REC_MENU_OPEN (post.c's EXIT continuation reads the REC menu's open table)"
#endif
static unsigned int xpp_menu_exit_table(void) { return menu_page_up() ? 1u : 0u; }
static int injection_due(void) { return 1; }
#endif
#ifdef XPP_MENU_KEY_DEFER_MS
int dispatch_elapsed_milliseconds(int start_ticks);
static unsigned int waiting_since;              /* since when nothing queued was delivered; 0 nothing queued */
#endif

/* Whether the next injection is a press (or an EXIT step) held back by a camera key that is down. */
static int injection_waits(void)
{
    if (!real_keys_down) return 0;
    if (key_head != key_tail) return !(key_queue[key_head % KEY_QUEUE] & (KEY_RELEASE | KEY_GIVEN_BACK));
    return exit_backs != 0;
}
/* Post KEY_MARK events until every deliverable queue entry (or the next EXIT step) has one outstanding. */
static void post_marks(void)
{
    unsigned int want = injection_waits() ? 0 : key_head != key_tail ? key_tail - key_head : exit_backs ? 1 : 0;
    while (marks_out < want) {
        if (xpp_stock_ui_post(XPP_MENU_POST_CODE, KEY_MARK)) { ++xpp_menu_key_counts[0]; return; }   /* again at the next event */
        ++marks_out;
    }
}
static void stop_exit(void) { if (exit_backs) ++xpp_menu_key_counts[3]; exit_backs = 0; }
/* The next EXIT BACK may go: the menu is up and moved since the last one. */
static int exit_step(void)
{
    unsigned int table = xpp_menu_exit_table();
    if (!table) { stop_exit(); return 0; }
    if (table == exit_table) {                  /* the last BACK has not moved the menu (yet) */
        if (++exit_stalls >= EXIT_STALLS) stop_exit();
        return 0;
    }
    exit_table = table;
    exit_stalls = 0;
    --exit_backs;
    ++xpp_menu_key_counts[2];
    return 1;
}
/* The key to deliver now (code | KEY_RELEASE for a release), or 0. */
static unsigned int next_key(void)
{
    unsigned int k;
    while (key_head != key_tail) {
        k = key_queue[key_head % KEY_QUEUE];
        if (k & KEY_RELEASE) { ++key_head; return k; }
        if (real_keys_down && !(k & KEY_GIVEN_BACK)) return 0;   /* after the camera's keys are up */
        int (*check)(void) = 0;
        if (checked_press && checked_press_index == key_head) {
            check = checked_press;
            checked_press = 0;
        }
        if (injection_due() && (!check || check())) { ++key_head; return k; }
        key_head += 2;                          /* the menu closed or the check refused: discard the pair */
        ++xpp_menu_key_counts[1];
    }
    if (!exit_backs || real_keys_down || !exit_step()) return 0;
    key_queue[key_tail++ % KEY_QUEUE] = (unsigned short)(9 | KEY_RELEASE);
    return 9;
}
/* After each event (`delivered`: it was an injected key): post the marks still wanted. With XPP_MENU_KEY_DEFER_MS, when
 * nothing queued was delivered for that long: presses held back by a camera key are dropped (and the camera's keys
 * taken as up: a release stock never routed must not hold injections back for good); otherwise the marks are taken
 * as lost and posted again. */
static void keys_after_event(int delivered)
{
    if (key_head == key_tail && !exit_backs) {
#ifdef XPP_MENU_KEY_DEFER_MS
        waiting_since = 0;
#endif
        return;
    }
#ifdef XPP_MENU_KEY_DEFER_MS
    {
        unsigned int now = (unsigned int)dispatch_elapsed_milliseconds(0) | 1u;
        if (delivered || !waiting_since) waiting_since = now;
        else if (FM_Elapsed_since(now, waiting_since) > XPP_MENU_KEY_DEFER_MS) {
            if (injection_waits()) {
                xpp_menu_key_counts[1] += (key_tail - key_head) / 2;
                checked_press = 0;
                key_head = key_tail;            /* only unsent pairs wait: the head is a press */
                stop_exit();
                real_keys_down = 0;
            } else marks_out = 0;
            waiting_since = now;
        }
    }
#endif
    post_marks();
}
int xpp_menu_post_checked_key(unsigned int code, int (*check)(void))
{
    if (key_tail - key_head > KEY_QUEUE - 2 || (check && checked_press)) return -16;
    if (check) {
        checked_press = check;
        checked_press_index = key_tail;
    }
    key_queue[key_tail++ % KEY_QUEUE] = (unsigned short)code;
    key_queue[key_tail++ % KEY_QUEUE] = (unsigned short)(code | KEY_RELEASE);
    post_marks();
    return 0;
}
int xpp_menu_post_key(unsigned int code)
{
    return xpp_menu_post_checked_key(code, 0);
}
/* The caller gave up on the keys it posted (Focalized UI's hand-off to stock's menu, out of time): presses still
 * waiting for the camera's keys are forgotten with their releases, so none is typed whenever those keys come up. A
 * release whose press went is kept. ui task only. */
void xpp_menu_post_forget(void)
{
    if (key_head == key_tail || (key_queue[key_head % KEY_QUEUE] & KEY_RELEASE)) return;
    checked_press = 0;
    key_head = key_tail;                        /* only unsent pairs wait: the head is a press */
}
/* A key of the camera's own that a key filter kept and now gives back to stock (FM_Input_sendToStock: bug-report's
 * report key released before its hold fired; on the X-S10 the DRIVE button, whose tap opens the drive popup). It is
 * that key, late, not a key of ours typed into stock's menu, so it does not wait for the camera's other keys: stock
 * gets it as it would have, whatever else is down. Waiting was wrong for it and could last for good on a body
 * without XPP_MENU_KEY_DEFER_MS: a code below 16 that is down with no release to come holds every waiting press
 * back. Stock's own key names give four of those codes to contacts that stay closed (POWER 6, ADAPTER 11, USB 13,
 * CARD 14), and a release stock read elsewhere leaves a button's bit set the same way. Emulator, X-S10 3.11,
 * 2026-12-22: with the bit of code 14 set, the DRIVE tap's pair stayed queued and the popup opened only when the
 * bit was cleared. ui task only; 0 queued, -16 full. */
int xpp_menu_post_given_back_key(unsigned int code)
{
    if (key_tail - key_head > KEY_QUEUE - 2) return -16;
    key_queue[key_tail++ % KEY_QUEUE] = (unsigned short)(code | KEY_GIVEN_BACK);
    key_queue[key_tail++ % KEY_QUEUE] = (unsigned short)(code | KEY_RELEASE);
    post_marks();
    return 0;
}
/* The dynamic EXIT: `backs` BACKs after the key that pops the open page, each sent only after the menu moved. */
int xpp_menu_post_exit(unsigned int backs)
{
    exit_backs = backs;
    exit_table = xpp_menu_exit_table();
    exit_stalls = 0;
    post_marks();
    return 0;
}

/* xpp_stock_key_post (xpp_stock_ui.h): key edges posted to stock as plain key messages, unlike the KEY_MARK
 * injection above, which routes a key only inside lib/menu's REC menu. `own` lists the posts the queue accepted
 * and whose events have not been received yet, as code | phase flags, in queue order: the queue is first in,
 * first out, so the received event that matches the oldest entry is that post. `owed` lists releases the queue
 * refused, posted again, oldest first, at every later event. ui task only. */
enum { OWN_POSTS = 8, OWED_RELEASES = 4, KEY_PHASE_BITS = 0xc00u, KEY_RELEASE_FLAG = 0x800u };
static unsigned int own[OWN_POSTS], own_head, own_count;
static unsigned int owed[OWED_RELEASES], owed_head, owed_count;
static int event_injected;
/* Debug/tests: [0] presses posted, [1] releases posted, [2] presses refused, [3] releases owed (refused once),
 * [4] releases lost (nothing left to owe them with). */
volatile unsigned int xpp_stock_key_counts[5];

static int own_post(unsigned int word)
{
    if (own_count == OWN_POSTS || xpp_stock_ui_post(word, 0)) return -16;
    own[(own_head + own_count++) % OWN_POSTS] = word;
    return 0;
}
static void post_owed(void)
{
    while (owed_count && !own_post(owed[owed_head])) {
        owed_head = (owed_head + 1) % OWED_RELEASES;
        --owed_count;
        ++xpp_stock_key_counts[1];
    }
}
int xpp_stock_key_post(unsigned int code, int release)
{
    unsigned int word = code | (release ? KEY_RELEASE_FLAG : 0);
    if (code & KEY_PHASE_BITS) return -22;
    post_owed();
    if (!release) {
        if (owed_count || own_post(word)) { ++xpp_stock_key_counts[2]; return -16; }
        ++xpp_stock_key_counts[0];
        return 0;
    }
    if (!owed_count && !own_post(word)) { ++xpp_stock_key_counts[1]; return 0; }
    if (owed_count == OWED_RELEASES) { ++xpp_stock_key_counts[4]; return -16; }
    owed[(owed_head + owed_count++) % OWED_RELEASES] = word;
    ++xpp_stock_key_counts[3];
    return 0;
}
int xpp_stock_key_event_injected(void) { return event_injected; }
unsigned int xpp_stock_physical_keys_down(void) { return real_keys_down; }
static unsigned int consume_mask;               /* keys whose physical presses are consumed now */
static unsigned int consumed_down;              /* consumed presses whose releases are consumed too */
void xpp_stock_keys_consume(unsigned int mask) { consume_mask = mask; }
/* Whether the physical key event is consumed (not routed to stock). */
static int consume_physical(const struct ui_event *event)
{
    unsigned int bit = real_key_bit(event->code);
    if ((event->flags & KEY_PHASE_BITS) == KEY_RELEASE_FLAG) {
        if (!(consumed_down & bit)) return 0;
        consumed_down &= ~bit;
        return 1;
    }
    if (!(consume_mask & bit) && !(consumed_down & bit)) return 0;
    consumed_down |= bit;
    return 1;
}
/* Whether the event just received is the oldest of the posts still listed. */
static int own_event(const struct ui_event *event)
{
    if (!own_count || own[own_head] != (event->code | (event->flags & KEY_PHASE_BITS))) return 0;
    own_head = (own_head + 1) % OWN_POSTS;
    --own_count;
    return 1;
}

/* Debug/tests: the last argument and flags each key code (< 16) came with. */
volatile unsigned int xpp_menu_key_args[16], xpp_menu_key_flags[16];
/* The argument of the event the key step is looking at (menu_entries.c rewrites it with a code). */
unsigned int *xpp_menu_event_argument;
#ifdef XPP_MENU_UI_IDLE_TIMER
/* A key a filter or a row's activate keeps never reaches stock's dispatch, which restarts stock's
 * inactivity timer (UI timer 3, the one AUTO POWER OFF names) at every key; without this the camera
 * powers off that long after a mod popup opened however many keys it took. The target names the
 * word stock keeps timer 3's handle in (XPP_MENU_UI_IDLE_TIMER, zero while it does not run) and
 * declares ui_restart_timer3_from_settings, which cancels and recreates it from the settings. Only a
 * running timer is restarted: where stock stopped it (a cable, a power hold), a kept key starts none.
 * lib/input/xp5/idle.c is the same step on X-Processor 5. */
void ui_restart_timer3_from_settings(void);
volatile unsigned int xpp_menu_idle_restarts;   /* debug/tests: restarts for kept keys */
static void kept_activity(void)
{
    if (!*(const volatile unsigned int *)XPP_MENU_UI_IDLE_TIMER) return;
    ui_restart_timer3_from_settings();
    ++xpp_menu_idle_restarts;
}
#else
static void kept_activity(void) {}
#endif
/* The event ui_next_event_hook last answered was the menu's own work. ui task only. */
static unsigned int dispatching_post;
int x70_menu_dispatch_is_post(void) { return (int)dispatching_post; }
void x70_menu_post_is_input(void) { dispatching_post = 0; }

int ui_next_event_hook(unsigned int *args)
{
    /* A start that has not reached a UI mode runs stock alone: the hook declines before it
     * records or stores anything (FM_XppUi_started latches, so posted menu events keep their
     * route if the mode changes later). */
    if (!FM_XppUi_started())
        return 0;
    struct ui_event *event = (struct ui_event *)args[0];
    int status = FM_ENTRY_ARGS_STOCK(ui_next_event_hook, int (struct ui_event *))(event), delivered = 0, taken;
    dispatching_post = 0;
    if (xpp_menu_navigation_event) xpp_menu_navigation_event();
#ifdef XPP_MENU_REC_MENU_OPEN
    xpp_menu_entries_event();
#endif
    event_injected = status == 0 && own_event(event);
    if (status == 0 && !event_injected) {
        if (event->code < 16) {
            xpp_menu_key_args[event->code] = event->argument;
            xpp_menu_key_flags[event->code] = event->flags;
        }
        unsigned int bit = real_key_bit(event->code);
        if (bit) {
            if ((event->flags & 0xc00u) == 0) real_keys_down |= bit;
            else if ((event->flags & 0xc00u) == 0x800) real_keys_down &= ~bit;
            if (consume_physical(event)) status = 1;
        }
    }
    xpp_menu_event_argument = &event->argument;
    if (status == 0 && event->code == XPP_MENU_POST_CODE && event->argument == KEY_MARK) {
        unsigned int k = next_key();
        if (marks_out) --marks_out;
        if (!k) status = 1, dispatching_post = 1;       /* nothing due: route nothing */
        else {                                          /* an injected key: route it as the camera's own */
            event->code = k & 0xff;
            event->argument = 0;
            event->flags = (unsigned short)(k & KEY_RELEASE ? 0x800 : 0);
            ++xpp_menu_injected_keys;
            delivered = 1;
        }
    }
    if (status == 0 && event->code == XPP_MENU_POST_CODE) {
        dispatching_post = 1;          /* unless the callback delivers input (x70_menu_post_is_input) */
        run_posted(event->argument);
        status = 1;                    /* the `ui` loop clears the event and dispatches it empty */
    } else if (status == 0 && event->code == 0) {
        /* stock's null event (a throttled dial event, 0x145754c): no key, nothing for the filters or the key step */
    } else if (status == 0 && ui_mode >= MODE_REC && ui_mode <= MODE_SETUP_PLAY &&
               (taken = xpp_menu_input(event->code, event->argument, event->flags)) != 0) {
        if (FM_INPUT_KEY_IS_TO_STOCK(taken))
            event->code = FM_INPUT_KEY_TO_STOCK_CODE(taken);   /* stock receives it as another key */
        else {
            status = 1;                /* a key filter took the event */
            kept_activity();
        }
    } else if (status == 0 && xpp_menu_entries_key(&event->code, event->flags)) {
        status = 1;                    /* a row's activate consumed the key */
        kept_activity();
    }
    keys_after_event(delivered);
    event_injected = 0;
    post_owed();
    posts_after_event();
    if (xpp_menu_post_drained) xpp_menu_post_drained();
    args[0] = (unsigned int)status;
    return 1;
}

FM_HOOK_ENTRY_ARGS(ui_next_event, ui_next_event_hook);
