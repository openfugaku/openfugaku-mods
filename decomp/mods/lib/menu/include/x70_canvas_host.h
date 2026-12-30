/* Opt-in live-view navigation around the released graphics-slot adapter. */
#ifndef X70_CANVAS_HOST_H
#define X70_CANVAS_HOST_H
#include "x70_canvas.h"
#include "x70_dialog.h"

enum x70_host_action_kind { X70_HOST_STAY, X70_HOST_GOTO, X70_HOST_CLOSE };
struct x70_host_action { enum x70_host_action_kind kind; unsigned int screen, row; };
struct x70_host_event {
    void *user;
    unsigned int screen, row, previous_row, key, phase;
    int value;
};
struct x70_host_callbacks {
    struct x70_host_action (*highlight_changed)(const struct x70_host_event *);
    struct x70_host_action (*activate)(const struct x70_host_event *);
    struct x70_host_action (*back)(const struct x70_host_event *);
    struct x70_host_action (*choice_selected)(const struct x70_host_event *);
};
/* Explicit popup transaction adapter, supplied by the settings owner.
 * enter/move/accept return -2 on refusal; move returns -1 for no change,
 * otherwise the accepted logical index. accept returns the committed index
 * (-1 is unset). cancel discards through the settings owner. These calls
 * run in UI, never UILIB and never across the menu-close barrier. */
struct x70_canvas_popup {
    void *user;
    int (*enter)(void *user);
    int (*move)(unsigned int key, unsigned int phase, void *user);
    int (*accept)(void *user);
    void (*cancel)(void *user);
};
#define X70_CANVAS_SCREEN_WRAP 1u
struct x70_canvas_screen {
    unsigned int id, rows, slots;
    /* 0: row navigation; 1..host.slot_count: focused table slot. */
    unsigned int focus;
    /* HOME: consumer commits/previews EACH accepted LEFT/RIGHT step;
     * no popup entry or stage. Return logical index, -1 if unchanged. */
    int (*inline_choice)(unsigned int row, unsigned int key,
                         unsigned int phase, void *user);
    const struct x70_canvas_popup *popup; /* only opened popups stage */
    unsigned int flags; /* WRAP affects ordinary row UP/DOWN, including repeats */
};
struct x70_canvas_live_host {
    const struct x70_menu_item *overlay; /* consumer or later stock adapter */
    const struct x70_canvas *slots; /* stable table, body_fn on every pass */
    unsigned int slot_count;
    const struct x70_canvas_screen *screens;
    unsigned int screen_count;
    void *user;
    struct x70_host_callbacks callbacks;
    /* Optional full-screen physical-key owner, before default navigation.
     * -1 forwards the current packet unchanged to stock; other returns own
     * it. Owned presses retain repeats/releases through close. Stock
     * operation notifications never enter this callback. NULL keeps the
     * ordinary row/focused-slot/popup key policy. */
    int (*raw_input)(unsigned int key, unsigned int phase, void *user);
};
/* Mount/open inside activate, then return KEY_TO_STOCK(BACK). No redraw
 * during menu close; live hosts always retain HIDE_INFO. */
int x70_canvas_open_host(const struct x70_menu_item *owner,
                         const struct x70_canvas_live_host *, unsigned int screen);
/* The opening declaration owns all screens in this immutable host table. */
#define x70_canvas_open_host(owner,host,screen) ({ \
    static const unsigned int walkthrough_host[2] \
    __attribute__((used, aligned(4), section(".x70mod.walkthrough_canvas_hosts"))) = \
        { (unsigned int)&(owner), (unsigned int)(host) }; \
    (x70_canvas_open_host)(&(owner), (host), (screen)); })
int x70_canvas_host_goto(const struct x70_canvas_live_host *, unsigned int screen);
/* Table/descriptor storage is read-only after mount. Counts are copied into
 * host state; use set_rows instead of editing screen.rows. GOTO's row is
 * clamped to that count; existing goto selects row 0. Empty counts use row 0.
 * goto_row is quiet during menu close, like goto, and emits no highlight
 * callback. set_row/set_rows notify highlight_changed only when a current
 * row moves (key=0, phase=PRESS, value=-1), honoring its returned action.
 * Empty ordinary rows consume directions/OK without activation or cycling;
 * BACK remains available. Focused graphics and popup adapters own their input.
 * A count update that would move a row is refused during menu close; quiet
 * count updates can run then. set_row requires the visible live host. */
int x70_canvas_host_goto_row(const struct x70_canvas_live_host *, unsigned int screen, unsigned int row);
int x70_canvas_host_set_row(const struct x70_canvas_live_host *, unsigned int row);
int x70_canvas_host_set_rows(const struct x70_canvas_live_host *, unsigned int screen, unsigned int rows);
int x70_canvas_host_close(const struct x70_canvas_live_host *);
int x70_canvas_host_busy(const struct x70_canvas_live_host *, unsigned int busy);
int x70_canvas_host_notice(const struct x70_canvas_live_host *, const char *text);
int x70_canvas_host_notice_style(const struct x70_canvas_live_host *, const char *text,
                                enum x70_dialog_notice_style);
/* Optional third argument selects INFO/WARNING; two arguments keep WARNING.
 * Taking the function address still names the two-argument ABI. */
#define X70_CANVAS_NOTICE_SELECT(_1,_2,_3,NAME,...) NAME
#define x70_canvas_host_notice(...) X70_CANVAS_NOTICE_SELECT(__VA_ARGS__, \
    x70_canvas_host_notice_style,x70_canvas_host_notice)(__VA_ARGS__)
/* UILIB: draw after host content to retain it outside the stock notice.
 * The host may instead return early for a notice-only busy screen. */
int x70_canvas_host_draw_notice(const struct x70_canvas_live_host *);
/* UI tick may enter a deferred popup after menu close; 0 means not ready. */
int x70_canvas_host_ready(const struct x70_canvas_live_host *);
int x70_canvas_host_choice_selected(const struct x70_canvas_live_host *, int value);
unsigned int x70_canvas_host_screen(void);
unsigned int x70_canvas_host_row(void);
#define X70_CANVAS_HOST_STREAM_OVERFLOW 1u
unsigned int x70_canvas_host_status(void);
void x70_canvas_host_clear_status(unsigned int mask);
#endif
