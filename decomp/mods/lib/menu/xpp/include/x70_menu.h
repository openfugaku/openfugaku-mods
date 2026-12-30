/* lib/menu on the X-Processor Pro 2.11: X70_MENU_ITEM declarations become rows the
 * X-T20 menu engine (lib/menu/xpp) serves. This body's x70_menu.h, selected by
 * lib/menu/lib.json's xpp "include" in place of the X70 API. Contract: README.md.
 *
 * A declaration keeps the shared form, for example
 *
 *     X70_MENU_ITEM(my_item, VALUE) = {
 *         .parent = &ui_save_data_menu_node, .key = X70_SAVE_DATA_MENU_KEY(1),
 *         .label = "MY ROW", .file = &my_settings, .value = &my_value,
 *         .choices = my_choices, .choice_labels = my_labels,
 *     };
 *
 * The engine then gives it a row in its parent's list (here SET UP > SAVE DATA
 * SET-UP) and in the Fn and Q value lists, with the same behavior as an
 * XPP_MENU_ENTRY with that .setup_list: the row's title is .label, its values are
 * .choice_labels in .choices order, it shows the choice whose value equals *.value,
 * and choosing one stores that value and requests the save of .file.
 *
 * The parent picks the list: lib/menu-save-data's ui_save_data_menu_node (SAVE DATA
 * SET-UP), lib/menu-shooting's ui_shooting_menu_node (the REC menu's I.Q. page) or
 * lib/menu-setup's ui_setup_menu_node (the SET-UP tab's section list).
 *
 * Only the fields declared here exist. A declaration that sets any other field of
 * the X70 item does not compile, and another parent does not build (its symbol is
 * not defined on this body). */
#ifndef X70_MENU_H
#define X70_MENU_H

#include "fm_menu_kind.h"

/* XPP enrollment carries Q/Fn pointers without reading native tree records. */
#define X70_MENU_OPAQUE_QFN 1

#include "xpp_menu_entries.h"

/* Volatile access, as the X70 x70_menu.h defines it for shared sources. */
#ifndef READ
#define READ(lvalue) (*(volatile __typeof__(lvalue) *)&(lvalue))
#define WRITE(lvalue, value) (*(volatile __typeof__(lvalue) *)&(lvalue) = (value))
#endif

/* Shared sources name the X70 types; on this body they are the engine's. */
#define x70_menu_item xpp_menu_item
#define x70_menu_choices xpp_menu_choices
#define x70_menu_page xpp_menu_page
/* A stock node a declaration names as its parent (`extern struct x70_menu_node
 * ui_shooting_menu_node;` in shared sources) is a list identity here; the node's X70
 * fields do not exist. */
#define x70_menu_node xpp_menu_list
/* The X70's 32-byte menu record (x70_menu_types.h), as caller-owned storage only: shared
 * sources declare record arrays (Q choice records for resources/qfn-native), which nothing
 * on this body reads or fills. */
struct x70_menu_record { int word[8]; };

/* The declaration's stable settings identity. Its name is the C identifier, as on X70;
 * the item and this record stay in the card link, and the record names the item so the
 * declarations can be read back from a built image. */
/* The item's settings id: 0x7000 + its index among the card's items in key order, or 0
 * when it is not on the card or the engine has not built its tables yet. The value is
 * read and set through xpp_menu_settings.h. */
unsigned int x70_menu_item_setting(const struct xpp_menu_item *item);

/* Post one callback to the native `ui` task; -16 means the bounded queue (16) is full, -5
 * that stock refused the event. The callback must not block. Any ThreadX thread may post,
 * not an interrupt handler. A continuation is an ordinary post here. README.md. */
int x70_menu_post(void (*callback)(void));
int x70_menu_post_continuation(void (*callback)(void));
/* Called from a posted callback that delivers the photographer's own input,
 * such as a touch the menu keeps from stock: stock counts this post as
 * activity, as it does a key. Any other post is the menu's own work, which
 * keeps the camera awake on no body (xpp/activity.c). */
void x70_menu_post_is_input(void);
/* Whether the event stock dispatches now is what such work left. */
int x70_menu_dispatch_is_post(void);
/* UI task: while a menu is open, make the current settings stock's checkpoint
 * (bank_snapshot(0)) so DISP/BACK no longer restores older values. Call it after code changes
 * settings outside a stock commit. No effect outside the menu modes. */
void x70_menu_refresh_checkpoint(void);
/* UI task only: whether this callback is still published in the bounded
 * queue. Does not yield or mutate it. A running callback has already left
 * the queue, so it can post its next bounded unit of work. */
int xpp_menu_post_pending(void (*callback)(void));
/* Redraw the menu page that is up (SETUP_REC/SETUP_PLAY) once, on the `ui` task; requests
 * before it runs share it; elsewhere nothing happens. x70_menu_refresh is the same. */
void x70_menu_redraw(void);
void x70_menu_refresh(void);
/* The shared choice callback's request for one redraw after its popup closes. Stock
 * re-reads the shown value here, so the request needs no deferred redraw. */
int x70_menu_redraw_after_choice_close(const struct xpp_menu_item *item);
/* Rebuild one declared catalog within the engine's checked bounds. Returns -2
 * for an unknown item and -28 when a live count exceeds its declared/storage
 * capacity. No catalog is silently truncated. Call on the UI task. */
int x70_menu_refresh_choices(const struct xpp_menu_item *item);
unsigned int x70_menu_page_context(void);
const struct xpp_menu_item *x70_menu_page_opener(void);
/* Exact state observation: REC and the located native menu-active byte is zero.
 * Reported camera MENU open/down/close transitions confirm this byte as 0/1/1/0
 * while mode stays REC and the closed node pointer is stale (2026-11-08).
 * Fn/Q/other overlay coverage remains unqualified. This is neither action
 * permission nor a shooting-idle guarantee. */
int x70_menu_rec_without_active_menu(void);
/* 1 while a presenter shows a screen over live view; no presenter here. */
extern int (*x70_menu_presenter_open)(void);
/* Horizontal extent in LCD pixels of the footer hints the menu draws, as for the X70's
 * (x70_menu.h): 1 with *left and *right set, or 0 when no hint is known and callers keep their
 * default placement. The X-Processor Pro and the X-T30 track none (xpp/footer_hints.c); the X-T3
 * and the X-T4 report the help-bar parts of the latest screen stock drew (xp4/footer_hints.c), in
 * the layout of the frame being painted. */
int x70_menu_footer_hints(int *left, int *right);

/* The phase values of the input observer, and of lib/input's key filters (fm_input.h), which
 * run on the `ui` task's events in REC, PLAY and the set-up modes: README.md "Key filters". */
#define X70_MENU_KEY_PRESS 0u
#define X70_MENU_KEY_REPEAT 0x40u
#define X70_MENU_KEY_RELEASE 0x80u
#define X70_MENU_KEY_PHASE_MASK 0xc0u
#define X70_MENU_KEY_NOTIFICATION_MIN 0x300u
/* Called for every event before the filters; it must not consume. */
extern void (*x70_menu_input_observer)(unsigned int, unsigned int, unsigned int);
/* Optional, set by the mod that reassigns physical controls: 1 when `code` is the key of a
 * control it has bound to an action, whose shooting-display presses are that mod's. A filter
 * registered after it (a presenter that would open its own screen on the key) leaves such a
 * press to it. */
extern int (*x70_menu_key_reassigned)(unsigned int code);

/* An activate return value: pass the key on to stock rewritten as `code` (0..63), its
 * repeats and release too. activate receives event 0x10 for MENU/OK or RIGHT. */
#define X70_MENU_KEY_TO_STOCK(code) (-0x100 - (int)(code))
typedef int (*x70_menu_event_fn)(const struct xpp_menu_item *item, int event);

/* Host checks build these declarations as Mach-O objects on macOS. */
#if defined(__APPLE__)
#define X70_MENU_SETTINGS_SECTION_ "__DATA,__x70_settings"
#define X70_MENU_ITEMS_SECTION_ "__DATA,__x70_items"
#define X70_MENU_NEVER_SHOWN_SECTION_ "__DATA,__x70_never"
#define X70_MENU_CHOICE_KEYS_SECTION_ "__DATA,__x70_keys"
#else
#define X70_MENU_SETTINGS_SECTION_ ".x70mod.menu_settings"
#define X70_MENU_ITEMS_SECTION_ ".x70mod.menu_items"
#define X70_MENU_NEVER_SHOWN_SECTION_ ".x70mod.walkthrough_never_shown"
#define X70_MENU_CHOICE_KEYS_SECTION_ ".x70mod.walkthrough_choice_keys"
#endif
#define X70_MENU_ITEM(name, kind) X70_MENU_ITEM_OF_FEATURE(name, kind, XPP_MENU_FEATURE)
/* X70_MENU_ITEM owned by an explicit feature; 0 is always shown. */
#define X70_MENU_ITEM_OF_FEATURE(name, kind, feature) \
    X70_MENU_ITEM_KIND(name, kind); \
    extern const struct xpp_menu_item name; \
    static const struct xpp_menu_setting xpp_menu_setting_##name \
        __attribute__((section(X70_MENU_SETTINGS_SECTION_), used, aligned(4))) = \
            { &name, #name, (feature) }; \
    const struct xpp_menu_item name \
    __attribute__((section(X70_MENU_ITEMS_SECTION_), used, aligned(4)))

/* Same hidden-declaration contract as the shared menu frontend. */
int x70_menu_never_visible(const struct xpp_menu_item *item);
#define X70_MENU_NEVER_SHOWN(name) \
    static const unsigned int x70_menu_never_shown_##name[2] \
    __attribute__((used, aligned(4), section(X70_MENU_NEVER_SHOWN_SECTION_))) = \
        { (unsigned int)&(name), __builtin_offsetof(struct xpp_menu_item, visible) }

/* The choice indices of a dynamic chooser that commit a value, when its capacity also holds rows
 * that do not (a paged list's PREV and NEXT). Walkthrough coverage requires exactly these options;
 * without it every row up to the capacity is one. Unloaded: the guest never reads it. */
#define X70_MENU_CHOICE_KEYS(item, ...) \
    static const unsigned int walkthrough_choice_keys_##item[] \
    __attribute__((used, aligned(4), section(X70_MENU_CHOICE_KEYS_SECTION_))) = { \
        (unsigned int)&(item), sizeof((unsigned int[]){__VA_ARGS__}) / sizeof(unsigned int), __VA_ARGS__ }

#endif
