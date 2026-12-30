/* TONE CURVE on the X-Processor Pro (x100f-212): the X70 mod's one SHOOTING MENU row for HIGHLIGHT
 * TONE and SHADOW TONE (../README.md), as one I.Q. row (lib/menu-shooting). the X100F port notes: the
 * camera check, persistence and what is left out.
 *
 * - The I.Q. list shows TONE CURVE in the X70 slot (menu-order's layout), its value "H+1 S-1", and
 *   no stock HIGHLIGHT TONE or SHADOW TONE row (an XPP_MENU_ROW_RULE hide, as the X70 replaces one
 *   and hides the other). The X-T20 Q catalog makes the same substitution
 *   and presents the retired SHADOW TONE choice as the native NONE tile.
 * - XPP_TONE_CURVE_SCREEN (x100f-212.h): MENU/OK or RIGHT opens the X70's full screen over live
 *   view (HIGHLIGHTS left, SHADOWS right, tick scales): LEFT/RIGHT choose, UP/DOWN change at once,
 *   MENU/OK keeps (back to the menu), DISP/BACK restores (to the shooting screen), a half-press
 *   keeps. The screen owns its keys through its own state only (see the section below).
 *   Without the switch: the earlier two-row popup ("HIGHLIGHT <+1>" / "SHADOW -1"), UP/DOWN pick
 *   the row, LEFT/RIGHT change it, MENU/OK keeps, DISP/BACK restores.
 * - Values are stock's only: keys 0..6 = +4 .. -2 (setp_conv_tables[0x1ef] and [0x1f0], column 3
 *   in tenths 40 .. -20), the rows of recmenu_highlight_table / recmenu_shadow_table. Nothing is
 *   stored outside the stock settings. With the tone-steps mod on the card every step is 0.5 and the
 *   values are tone-steps' (tone_steps_xpp_current/select; half units). The X70 range
 *   is -2..+2 because the X70's stock range is; the X100F's stock range -2..+4 is kept.
 * - Each change reaches stock on the `ui` task through lib/session-ui's coalesced batch (one apply
 *   in flight, the last values win) as the stock apply (setp_apply_row), as the X70 publishes its
 *   previews.
 * - The row is disabled while stock or another mod's gray rule (d-range-priority) disables both
 *   stock rows; an axis disabled alone cannot be changed (the screen dims it).
 */
#include "x70mod.h"
#include <string.h>
#include "x70_menu.h"
#include "fm_input.h"
#ifdef XPP_TONE_CURVE_SCREEN
#include "x70_screen_overlay.h"
#endif
#include "xpp_menu_entries.h"
#ifndef XPP_MENU_LAYOUT_H
#include "xpp_menu_layout.h"
#endif
#include "xpp_menu_settings.h"
#include "session_ui.h"
#include "tone_curve_xpp.h"
#ifdef XPP_STILL_RAW_CONVERSION
#include "xpp_still_conversion.h"
#endif
#include "leica_x_menu.h"
#if defined(XPP_TONE_CURVE_QUICK) && !defined(XPP_TONE_CURVE_QUICK_ICON)
#include "xpp_stock_feel_icons.h"
#define XPP_TONE_CURVE_QUICK_ICON FM_STOCK_ICON(tone_curve)
#endif
#ifdef XPP_TONE_CURVE_PUBLISH
#include "fm_cardio.h"
#include "fm_cardio_shot.h"
#endif

#if !defined(XPP_MENU_ROW_GREY) || !defined(XPP_MENU_ROW_HIDE) || !defined(XPP_MENU_RELABEL)
#error "tone-curve/xpp needs lib/menu's XPP_MENU_ROW_GREY, XPP_MENU_ROW_HIDE and XPP_MENU_RELABEL (x100f-212.h)"
#endif
#if !defined(XPP_SETP_HIGHLIGHT) || !defined(XPP_SETP_SHADOW)
#error "tone-curve/xpp needs the target's XPP_SETP_HIGHLIGHT and XPP_SETP_SHADOW"
#endif

extern struct xpp_menu_list ui_shooting_menu_node;
extern volatile unsigned char ui_mode;
void setp_apply_row_hook_stock(void);       /* lib/menu's hooks: stock code past each hook */
void setp_effective_get_hook_stock(void);
void menucom_request_hook_stock(void);
typedef unsigned int setp_apply_row_fn(unsigned int, unsigned int);
typedef unsigned int setp_effective_get_fn(unsigned int);
typedef unsigned int menucom_request_fn(unsigned int, unsigned int);

enum { KEY_OK = 1, KEY_LEFT = 4, KEY_RIGHT = 5, KEY_BACK = 9 };   /* ui event codes (KEY_* names 0xea3940) */
enum { MENUCOM_ITEM = XPP_MENUCOM_PROPERTY, MODE_REC = 3, MODE_PLAY = 4, MODE_SETUP_PLAY = 6 };

/* Stock: the setting codes (menu table properties) and the I.Q. rows' item keys. */
static const unsigned int setting[TONE_CURVE_ITEMS] = {XPP_SETP_HIGHLIGHT, XPP_SETP_SHADOW};
static const unsigned int row[TONE_CURVE_ITEMS] = {TONE_CURVE_ROW_HIGHLIGHT, TONE_CURVE_ROW_SHADOW};

X70_SHARED struct tone_curve_xpp tone_curve;
/* The Focal editor uses the shared values and publish path. The stock OSD
 * editor must leave its drawing and physical keys to Focal for this session. */
static unsigned char focal_owner;
/* The row's two value labels (lib/menu copies them with xpp_menu_relabel). */
static char tone_curve_text[TONE_CURVE_ITEMS][XPP_MENU_LABEL] = {"-", "-"};
#ifdef XPP_TONE_CURVE_QUICK
extern const struct xpp_menu_entry FM_ToneCurve_quick;
#endif

static int menu_mode(void)
{
    unsigned int mode = ui_mode;
    return mode >= MODE_REC && mode <= MODE_SETUP_PLAY;
}

/* The stock value (whole steps -2..+4): setp_effective_get's case for the setting is
 * conv(code, input byte, column 2 -> row index), the row key 0..6. */
int tone_curve_read(unsigned int item)
{
    unsigned int key = FM_ENTRY_ARGS_STOCK(setp_effective_get_hook, setp_effective_get_fn)(setting[item]);
#ifdef XPP_TONE_CURVE_HALF_KEYS
    return tone_curve_half_of_key(key);                                    /* stock's own half steps */
#else
    if (TONE_CURVE_UNIT > 1) return tone_steps_xpp_current(item, key);    /* half units, the half step included */
    return tone_curve_value_of_key(key);
#endif
}

/* lib/development/xpp/movie-log: 1 while F-Log records with a neutral Highlight/Shadow stage and the tone rows are
 * greyed. Absent where it does not grey them: the row then opens, so it shows the stored values. */
extern int FM_Development_movieLogTonesNeutral(void) __attribute__((weak));

static int tones_neutral(void)
{
    return FM_Development_movieLogTonesNeutral && FM_Development_movieLogTonesNeutral();
}

/* The value the picture uses, for the row and the Q tile: 0 under F-Log. The stored
 * setting is not touched, so it shows again in the still modes. */
static int effective_tone(unsigned int item)
{
    return tones_neutral() ? 0 : tone_curve_read(item);
}

/* Give stock one axis's value (in this mod's units) through the stock apply. */
static void apply_value(unsigned int item, int value)
{
#ifdef XPP_TONE_CURVE_HALF_KEYS
    FM_ENTRY_ARGS_STOCK(setp_apply_row_hook, setp_apply_row_fn)(setting[item], tone_curve_key_of_half(value));
#else
    if (TONE_CURVE_UNIT > 1)        /* tone-steps: the stock value next to it, then the half step */
        (void)tone_steps_xpp_select(item, value);
    else
        FM_ENTRY_ARGS_STOCK(setp_apply_row_hook, setp_apply_row_fn)(setting[item],
                                                                  (unsigned int)tone_curve_key_of_value(value));
#endif
}

/* LEICA X selected: the film bakes in HIGHLIGHT -1 (film-sims). */
extern int xpp_film_leica_x_selected(void) __attribute__((weak));
static int film_bakes_highlight(void) { return xpp_film_leica_x_selected && xpp_film_leica_x_selected(); }

/* Stock's own answer for the stock row, and any mod's gray rule (d-range-priority's mode). While LEICA X is selected
 * HIGHLIGHTS is locked like a stock-locked item (dimmed, refused, SHADOWS first); nothing is written. */
int tone_curve_locked(unsigned int item)
{
    return (item == 0 && film_bakes_highlight()) || xpp_menu_row_greyed(MENUCOM_ITEM, row[item]) ||
        FM_ENTRY_ARGS_STOCK(menucom_request_hook, menucom_request_fn)(MENUCOM_ITEM, row[item]) != 0;
}

#ifdef XPP_STILL_RAW_CONVERSION
extern struct xpp_menu_list xpp_menu_raw_conversion_node;
extern const unsigned int *const setp_conv_tables[];
extern volatile unsigned char playback_raw_highlight, playback_raw_shadow;

enum { RAW_LIST_PROPERTY = 0x343, RAW_HIGHLIGHT_ROW = 9, RAW_SHADOW_ROW = 10 };
static const unsigned int raw_tone_property[TONE_CURVE_ITEMS] = {0x350, 0x351};
static const unsigned int raw_tone_row[TONE_CURVE_ITEMS] = {RAW_HIGHLIGHT_ROW, RAW_SHADOW_ROW};
static volatile unsigned char *const raw_tone_byte[TONE_CURVE_ITEMS] = {
    &playback_raw_highlight, &playback_raw_shadow,
};
static const enum FM_RawField raw_tone_field[TONE_CURVE_ITEMS] = {FM_RAW_HIGHLIGHT, FM_RAW_SHADOW};
static const void *volatile raw_tone_parent;

int FM_ToneCurve_hideRawList(unsigned int *args)
{
    /* This painter also draws other menus. Suppress the converter's list page while its replacement
     * editor owns the screen, and draw that page's title, panel and footer instead (below). */
    return args[0] == 0x4d && raw_tone_parent && ui_mode == MODE_PLAY;
}
FM_HOOK_ENTRY_ARGS(raw_menu_draw, FM_ToneCurve_hideRawList);

static int raw_tone_read(unsigned int axis)
{
    const unsigned int *table = setp_conv_tables[raw_tone_property[axis]];
    unsigned int native = *raw_tone_byte[axis];
    for (unsigned int key = 0; key < 7; ++key) {
        if (table[key * 4 + 2] != native)
            continue;
        int whole = tone_curve_value_of_key(key);
        unsigned int saved = FM_Xt20Raw_current(raw_tone_field[axis]);
        int half = (int)saved - 5;
        return TONE_CURVE_UNIT == 2 && saved && half / 2 == whole ? half : whole * TONE_CURVE_UNIT;
    }
    return 0;
}

static void raw_tone_commit(void)
{
    for (unsigned int axis = 0; axis < TONE_CURVE_ITEMS; ++axis) {
        int value = tone_curve.value[axis];
        if (tone_curve.locked[axis] || value == tone_curve.initial[axis])
            continue;
        const unsigned int *table = setp_conv_tables[raw_tone_property[axis]];
        int key = tone_curve_key_of_value(value / TONE_CURVE_UNIT);
        *raw_tone_byte[axis] = (unsigned char)table[key * 4 + 2];
        FM_Xt20Raw_apply(raw_tone_field[axis],
                        TONE_CURVE_UNIT == 2 && value % 2 ? (unsigned int)(value + 5) : 0);
    }
}
#endif

static void relabel(void)
{
    unsigned int i;
#ifdef XPP_TONE_CURVE_SCREEN
    if (0)                      /* the screen draws its own values; the row keeps the summary */
#else
    if (tone_curve.open)
#endif
        for (i = 0; i < TONE_CURVE_ITEMS; ++i)
            tone_curve_popup_text_units(tone_curve_text[i], i, tone_curve.value[i], tone_curve.locked[i], TONE_CURVE_UNIT);
    else {
        tone_curve_summary_text_units(tone_curve_text[0], tone_curve.shown[0], tone_curve.shown[1], TONE_CURVE_UNIT);
        tone_curve_summary_text_units(tone_curve_text[1], tone_curve.shown[0], tone_curve.shown[1], TONE_CURVE_UNIT);
    }
    if (!xpp_menu_relabel(&tone_curve_item)) ++tone_curve.relabels;
/* The Q tile's mod entry (the popup build's replacement) exists only with the two-row popup: the
 * screen build keeps stock's native combined HIGHLIGHT/SHADOW tile, as the X100F port does. */
#ifdef XPP_TONE_CURVE_QUICK
    if (!tone_curve.open)
        (void)xpp_menu_entry_recount(&FM_ToneCurve_quick,
            (XPP_TONE_CURVE_MAX - XPP_TONE_CURVE_MIN) * TONE_CURVE_UNIT + 1);
#endif
}

/* The list's value: the stock values, read again when they may have changed. */
static void refresh_summary(void)
{
    int h = effective_tone(0), s = effective_tone(1);
    if (tone_curve.labelled && h == tone_curve.shown[0] && s == tone_curve.shown[1]) return;
    tone_curve.shown[0] = h, tone_curve.shown[1] = s;
    tone_curve.labelled = 1;
    relabel();
}

#ifdef XPP_TONE_CURVE_QUICK
static const char *quick_summary(unsigned int index)
{
    (void)index;
    return tone_curve_text[0];
}

static void quick_format(unsigned int index, char *out)
{
    memcpy(out, quick_summary(index), XPP_MENU_LABEL);
}
#endif

static void redraw_open(void);   /* the open popup's list, or the full screen's shooting screen */

#ifdef XPP_TONE_CURVE_REC_SETPARAM
/* X-T20: stock's REC parameter request (request id 0x20c0000, the X100F's rec_setparam role).
 * The menu apply step sends it after setp_apply_row; reccont then rebuilds live view's
 * highlight/shadow stage (params_tone_copy). Without it every change kept the old live view
 * (emulator, card dev1: luma constant at 0 and +4 while stock's own HIGHLIGHT TONE popup
 * moved it). */
int rec_setparam(void);
static void publish(void) { (void)rec_setparam(); ++tone_curve.publishes; }
#elif defined(XPP_TONE_CURVE_PUBLISH)
#if !defined(XPP_CARDIO_SHOT_QUIET_MS) || !defined(XPP_CARDIO_UI_STATE) || !defined(XPP_CARDIO_BANK1_FLAG)
#error "XPP_TONE_CURVE_PUBLISH needs lib/cardio's capture signs (XPP_CARDIO_SHOT_QUIET_MS, _UI_STATE, _BANK1_FLAG)"
#endif
/* Stock's REC parameter publish (x100f-212.h XPP_TONE_CURVE_PUBLISH): setp_apply_row changes the settings, and
 * this sends them to reccont (message 0x20d), which rebuilds live view's highlight/shadow stage. Stock's own
 * popup runs the same pair on each cursor move (0x13a12bc); without it live view kept the old curve. */
int rec_setparam(void);
int rec_setparam_blocked(void);
enum { UI_STATE_S2_CHAIN = 13 };
static void publish(void)
{
    /* No live-view change while a shot is on (capture.md R1): S1 held (a stale S1 byte with the switch up does
     * not count), the S2 chain, or the still's bank-1 window. The still itself reads the settings per shot. */
    if (FM_Cardio_captureActive() || *(const volatile unsigned short *)XPP_CARDIO_UI_STATE == UI_STATE_S2_CHAIN ||
        *(const volatile unsigned char *)XPP_CARDIO_BANK1_FLAG != 0 || rec_setparam_blocked()) {
        ++tone_curve.held;
        return;
    }
    (void)rec_setparam();
    ++tone_curve.publishes;
}
#else
static void publish(void) {}
#endif

/* On the `ui` task (lib/session-ui): apply every value stock does not have yet, then show the
 * labels again. Stock code only for a changed value, and only in the menu modes. */
int tone_curve_flush(unsigned int unused, unsigned int unused2)
{
    unsigned int i, applied = 0;
    (void)unused, (void)unused2;
    ++tone_curve.flushes;
    if (!menu_mode()) { ++tone_curve.skipped; return -1; }
    for (i = 0; i < TONE_CURVE_ITEMS; ++i) {
        if (tone_curve.published[i] == tone_curve.value[i]) continue;
        apply_value(i, tone_curve.value[i]);
        tone_curve.published[i] = tone_curve.value[i];
        ++tone_curve.applies;
        applied = 1;
    }
    if (applied) publish(), refresh_summary();   /* once per batch, after both axes */
    if (tone_curve.open) {
        relabel();
        redraw_open();
        ++tone_curve.redraws;
    }
    return 0;
}

static void request_flush(void)
{
    session_ui_post_batch_coalesced(tone_curve_flush);
    if (session_ui_mailbox.enqueue_status) ++tone_curve.refused;
}

/* The popup closed (MENU/OK, DISP/BACK, or any other way stock left it): the list's labels. */
static void close_popup(void)
{
    unsigned int i;
    tone_curve.open = 0;
    focal_owner = 0;
    for (i = 0; i < TONE_CURVE_ITEMS; ++i) tone_curve.shown[i] = tone_curve.value[i];
    tone_curve.labelled = 1;
    relabel();
    ++tone_curve.closes;
}

/* The popup's two rows; outside it both labels are the summary (the list value, and the Q or Fn
 * chooser if someone assigns this row there: choosing a row there changes nothing). */
static unsigned int count(const struct x70_menu_item *item) { (void)item; return TONE_CURVE_ITEMS; }
static const char *label(const struct x70_menu_item *item, unsigned int index)
{
    (void)item;
#ifdef XP4_TARGET
    /* Focal's page reads the label after changes of its own that tone_curve_key never sees. */
    if (!tone_curve.open && menu_mode()) refresh_summary();
#endif
    return tone_curve_text[index < TONE_CURVE_ITEMS ? index : 0];
}
#ifdef XPP_TONE_CURVE_QUICK
enum {
    QUICK_FRONT_LEFT = 0x3c, QUICK_FRONT_RIGHT = 0x3d,
    QUICK_REAR_LEFT = 0x24, QUICK_REAR_RIGHT = 0x25,
    QUICK_TONE_VALUES = (XPP_TONE_CURVE_MAX - XPP_TONE_CURVE_MIN) * 2 + 1,
};
static unsigned int quick_axis;

/* An axis's value as Q steps it: the one a step asked for until the `ui` task
 * has applied it, else stock's. */
static int quick_value(unsigned int axis)
{
    return tone_curve.published[axis] != tone_curve.value[axis] ? tone_curve.value[axis] : tone_curve_read(axis);
}

static unsigned int quick_current(void)
{
    return (unsigned int)(quick_value(quick_axis) - XPP_TONE_CURVE_MIN * TONE_CURVE_UNIT);
}

static void quick_apply(unsigned int index)
{
    int value = (int)index + XPP_TONE_CURVE_MIN * TONE_CURVE_UNIT;
    if (value < XPP_TONE_CURVE_MIN * TONE_CURVE_UNIT || value > XPP_TONE_CURVE_MAX * TONE_CURVE_UNIT ||
        tone_curve_locked(quick_axis) || value == quick_value(quick_axis)) return;
    /* Applied on the `ui` task, as the screen's changes are. */
    if (tone_curve.published[quick_axis] == tone_curve.value[quick_axis])
        tone_curve.published[quick_axis] = tone_curve_read(quick_axis);
    tone_curve.value[quick_axis] = value;
    request_flush();
}

/* A dial detent on the TONE CURVE tile (front: HIGHLIGHT, rear: SHADOW): one
 * step, applied on the `ui` task, without stock's Q step (through it, stock's Q
 * put the setting back to an earlier value after some steps: emulator). */
static int quick_dial(unsigned int code)
{
    return code == QUICK_FRONT_LEFT || code == QUICK_FRONT_RIGHT ||
           code == QUICK_REAR_LEFT || code == QUICK_REAR_RIGHT;
}
static void quick_step(int direction)
{
    quick_apply((unsigned int)(quick_value(quick_axis) - XPP_TONE_CURVE_MIN * TONE_CURVE_UNIT + direction));
}

XPP_MENU_ENTRY(FM_ToneCurve_quick, .title = "TONE CURVE", .count = QUICK_TONE_VALUES,
    .format = quick_format, .get = quick_current, .set = quick_apply,
    .quick_list_icon = XPP_TONE_CURVE_QUICK_ICON, .quick_value_text = quick_summary,
    .assignment_exclusions = XPP_MENU_EXCLUDE_FN | XPP_MENU_EXCLUDE_Q);
const struct xpp_menu_quick_replacement xpp_menu_quick_replacement = {
    .entry = &FM_ToneCurve_quick,
    .live_summary = 1,
    .choice_key = XPP_Q_CHOICE_HIGHLIGHT, .item_key = XPP_TONE_CURVE_ROW_HIGHLIGHT,
    .retired_key = XPP_Q_CHOICE_SHADOW, .retired_item = XPP_TONE_CURVE_ROW_SHADOW,
    .empty_key = XPP_Q_CHOICE_NONE, .empty_item = XPP_Q_ITEM_NONE,
    /* The freed SHADOW slot shows CLARITY when that mod is on the card. */
    .retired_default = "clarity_item",
};

/* The Q tile's two values in half steps (lib/focal's Q model draws them and
 * their curve): read live, so the tile never shows a value stock has not
 * taken yet. */
int FM_XppQ_toneValues(signed char out[2])
{
    unsigned int axis;
    for (axis = 0; axis < TONE_CURVE_ITEMS; ++axis)
        out[axis] = (signed char)((tones_neutral() ? 0 : quick_value(axis)) * (2 / TONE_CURVE_UNIT));
    return 1;
}
#endif

#ifdef XPP_TONE_CURVE_SCREEN
/* ---- The full screen over live view (x100f-212: XPP_TONE_CURVE_SCREEN) ----
 *
 * The X70 screen (../README.md): HIGHLIGHTS on the left, SHADOWS on the right, each a vertical scale
 * with a tick per step (+4 at the top, -2 at the bottom: the X100F's stock range), a longer tick at
 * 0 and a marker (red on the chosen item), the name at the top and the value beside the scale.
 *
 * Opening: MENU/OK or RIGHT on the row (lib/menu .activate) reads both values and passes the press
 * to stock as DISP/BACK, which closes the I.Q. menu to the shooting screen, as the X70 row does.
 *
 * Key ownership: the screen does not use any stock menu or popup state. While it is open, this
 * filter (lib/menu's ui_next_event hook, ahead of stock's routing) takes the press, every repeat
 * and the release of UP/DOWN/LEFT/RIGHT, MENU/OK and DISP/BACK and of the focus lever, for the
 * presses it took itself (`owned`); a key pressed before the screen opened (the MENU/OK or RIGHT
 * that opened it) keeps going to stock until its release. Every other event passes on unchanged.
 * - LEFT/RIGHT choose the item; UP/DOWN change it one step, applied at once through the stock
 *   apply on the `ui` task (lib/session-ui), then the shooting screen is drawn again.
 * - MENU/OK keeps the values and closes the screen; stock then gets the press, which opens the
 *   menu again on the TONE CURVE row (stock reopens the menu where its cursor was: the screen was
 *   opened from that row).
 * - DISP/BACK applies the opening values again and closes the screen; with XPP_TONE_CURVE_BACK_TO_MENU
 *   (x100f-212) the menu opens again on the TONE CURVE row, as after MENU/OK: the key goes on to stock,
 *   and the REC idle state's action for that click (rec_key_action: 56 SETPARAM_ACCEPT, from DISP/BACK) is answered as 57
 *   (MENU/OK), once (below). Rewriting the event code instead does not work: stock derives the click's
 *   action below lib/menu's ui_next_event hook (emulator, camera test J). Without the switch the key is taken
 *   and the screen closes to the shooting screen (stock's DISP/BACK there changes the display layout).
 * - Shutter half-press (and full press), POWER: keep and close; stock gets the key.
 * - The screen also closes (keeping) when its context ends: ui mode not REC, or a menu (Q, MENU)
 *   is up again after the screen was shown.
 *
 * Drawing: type-7 rectangles and type-0xd text objects through osd_line_object_draw (lib/menu's
 * hook), the camera-proven OSD path (lib/framing, lib/menu's labels), submitted at the end of
 * each screen draw (screen_draw_finish, called by both stock screen-draw dispatchers after the
 * screen's own view draws), on the shooting screen only (ui mode REC, menu_open clear). */
extern volatile unsigned char menu_open;
extern char osd_canvas[];               /* +2 width, +6 height (u16) */
extern char osd_rectangle_template[];   /* the stock custom-frame line object, type 7 */
extern void osd_line_object_draw(void *object);
extern int osd_rotation_get(void);
extern void osd_rotation_set(int degrees);

enum {
    KEY_UP = 2, KEY_DOWN = 3, KEY_POWER = 6, KEY_S1 = 7, KEY_S2 = 8,
    LEVER_FIRST = 0x33, LEVER_UP = 0x33, LEVER_RIGHT = 0x35, LEVER_DOWN = 0x37, LEVER_LEFT = 0x39,
    LEVER_LAST = 0x3a,
};
enum {
    /* A few rotating objects: osd_line_object_draw consumes the object it is given (disposable and
     * film-sims draw with one static object), so 64 would only spend 5.4 KiB of the card's data
     * region; card cap11fp + this screen overflowed it by ~2.4 KiB. */
    OBJECT_SIZE = 0x54, OBJECTS = 4, OBJECTS_MAX = 128,
    OBJECT_TEXT = 0x8, OBJECT_TYPE = 0xc, OBJECT_X = 0x10, OBJECT_Y = 0x12, OBJECT_OFFSET = 0x14,
    OBJECT_W = 0x18, OBJECT_H = 0x1a, OBJECT_STYLE = 0x28, OBJECT_ALPHA = 0x3c,
    TEXT_OBJECT = 0xd, FONT = 30, TEXT_ADVANCE = 17, EDGE = 2, TEXT_BACKING = 60,   /* percent */
};
/* Colors as the rectangles take them: alpha percent at +0x3c and the panel's red, green and blue at
 * +0x3d..+0x3f. The low byte is what the panel shows as red (measured: stock's list panel 14,14,16
 * and its orange-brown arrows render exactly with this order). */
#define RGB(r, g, b) ((unsigned int)(b) << 16 | (unsigned int)(g) << 8 | (unsigned int)(r))
#define WHITE RGB(0xff, 0xff, 0xff)
#define BLACK RGB(0, 0, 0)
#define ACCENT RGB(0x9f, 0x75, 0x55)      /* the page's orange-brown accent (the ◀ arrow), 159,117,85 */
#define PANEL RGB(0x0e, 0x0e, 0x10)       /* the stock list panel, 14,14,16 */
#define ROW_GREY RGB(0x94, 0x94, 0x94)    /* an unselected stock list row, 148,148,148 */
#define TITLE_GREY RGB(0xc6, 0xc6, 0xc6)  /* the converter's title text and badge, 198,198,198 */
#define FOOTER_BLACK RGB(0x07, 0x07, 0x07)
#define PAGE_GREY RGB(0x22, 0x22, 0x22)   /* the page's backdrop, 34,34,34 */
#define PAGE_RAIL RGB(0x2e, 0x2e, 0x2e)   /* its left rail, 46,46,46 */
#define PAGE_RAIL_TOP RGB(0x36, 0x36, 0x36) /* the rail under the top edge, 54,54,54 */
#define PAGE_BAND RGB(0x30, 0x2f, 0x2f)   /* its top band, 48,47,47 */
#define PAGE_BOTTOM RGB(0x2a, 0x29, 0x29) /* its bottom band, 42,41,41 */
#define PAGE_EDGE RGB(0x40, 0x40, 0x40)   /* its top edge, 64,64,64 */

/* The RAW CONVERSION editor's screen (XPP_STILL_RAW_CONVERSION). The OSD canvas is 640x480 and the
 * panel presents it at 720x480, so x runs 8/9 of the panel's: the stock list page's turn on the
 * 720-wide screen (title bar, rounded list panel x 248..697 y 76..403, footer pill x 24..495
 * y 407..456) converted to the canvas. Stock's page is suppressed while the editor is open, so the
 * page (backdrop, title bar, image window and footer) is drawn here in stock's places and colours. */
enum {
    RAW_RAIL_X0 = 21, RAW_RAIL_X1 = 40,             /* the left rail, stock x 24..44 */
    RAW_EDGE_Y = 2, RAW_BAND_Y = 16, RAW_FOOT_Y = 464, RAW_RAIL_BOTTOM_Y = 478,
    RAW_TITLE_X0 = 60, RAW_TITLE_Y0 = 24, RAW_TITLE_X1 = 640, RAW_TITLE_Y1 = 72,   /* stock 68..720, 24..71 */
    RAW_TITLE_FONT = 36, RAW_TITLE_X = 130, RAW_TITLE_Y = 30,     /* "RAW CONVERSION", 198 grey */
    RAW_BADGE_X0 = 84, RAW_BADGE_Y0 = 31, RAW_BADGE_X1 = 124, RAW_BADGE_Y1 = 63, RAW_BADGE_FONT = 21,
    RAW_WINDOW_X0 = 57, RAW_WINDOW_Y0 = 184, RAW_WINDOW_X1 = 199, RAW_WINDOW_Y1 = 296,   /* stock 64..224, 184..296 */
    RAW_PANEL_X0 = 220, RAW_PANEL_Y0 = 76, RAW_PANEL_X1 = 620, RAW_PANEL_Y1 = 404, RAW_PANEL_RADIUS = 7,
    RAW_TEXT_FONT = 32, RAW_TEXT_ADVANCE = 18,
    RAW_HEADING_X = 242, RAW_HEADING_Y = 101,       /* the list's first row, its text 24 px in */
    RAW_AXIS_Y = 149, RAW_AXIS_H = 46, RAW_BAR_HALF = 96,
    RAW_COLUMN_0 = 320, RAW_COLUMN_1 = 520,
    RAW_SCALE_TOP = 216, RAW_SCALE_BOTTOM = 382, RAW_VALUE_DX = 32, RAW_VALUE_DY = 18, RAW_VALUE_EDGE = 8,
    RAW_FOOTER_X0 = 21, RAW_FOOTER_Y0 = 407, RAW_FOOTER_Y1 = 457, RAW_FOOTER_RADIUS = 22,
    RAW_GLYPH_X = 20, RAW_GLYPH_Y = 417, RAW_GLYPH_W = 56, RAW_GLYPH_H = 30, RAW_GLYPH_FONT = 20, RAW_GLYPH_ADVANCE = 11,
    RAW_FOOTER_FONT = 36, RAW_FOOTER_ADVANCE = 19, RAW_FOOTER_GAP = 6, RAW_FOOTER_GROUP = 32, RAW_FOOTER_PAD = 36,
    RAW_TICK_HALF = 9, RAW_TICK_ZERO = 16, RAW_MARK_HALF = 24,
};

static unsigned char objects[OBJECTS][OBJECT_SIZE] __attribute__((aligned(4)));
static unsigned int used;
static int canvas_w, canvas_h;
static char value_tone_curve_text[TONE_CURVE_ITEMS][12];

static unsigned int canvas16(unsigned int offset)
{
    return (unsigned int)((unsigned char *)osd_canvas)[offset] | (unsigned int)((unsigned char *)osd_canvas)[offset + 1] << 8;
}
static void put16(unsigned char *object, unsigned int offset, int value)
{
    object[offset] = (unsigned char)value;
    object[offset + 1] = (unsigned char)(value >> 8);
}
static int sx(int x) { return tone_curve_scale_x(canvas_w, x); }
static int sy(int y) { return tone_curve_scale_y(canvas_h, y); }

static unsigned char *next_object(void)
{
    unsigned char *object;
    unsigned int i;
    if (used >= OBJECTS_MAX) return 0;
    object = objects[used++ % OBJECTS];
    for (i = 0; i < OBJECT_SIZE; ++i) object[i] = (unsigned char)osd_rectangle_template[i];
    return object;
}

/* A rectangle in canvas pixels, clipped to the canvas. */
static void pixel_rect(int x0, int y0, int x1, int y1, unsigned int colour, unsigned int alpha)
{
    unsigned char *object;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > canvas_w) x1 = canvas_w;
    if (y1 > canvas_h) y1 = canvas_h;
    if (x1 <= x0 || y1 <= y0 || !(object = next_object())) return;
    put16(object, OBJECT_X, x0);
    put16(object, OBJECT_Y, y0);
    put16(object, OBJECT_OFFSET, 0);
    put16(object, OBJECT_OFFSET + 2, 0);
    put16(object, OBJECT_W, x1 - x0);
    put16(object, OBJECT_H, y1 - y0);
    object[OBJECT_ALPHA] = (unsigned char)alpha;
    object[OBJECT_ALPHA + 1] = (unsigned char)colour;
    object[OBJECT_ALPHA + 2] = (unsigned char)(colour >> 8);
    object[OBJECT_ALPHA + 3] = (unsigned char)(colour >> 16);
    osd_line_object_draw(object);
}

/* A rectangle in X70 coordinates (the shooting screen's layout), scaled to the canvas. */
static void rect(int x0, int y0, int x1, int y1, unsigned int colour, unsigned int alpha)
{
    pixel_rect(sx(x0), sy(y0), sx(x1), sy(y1), colour, alpha);
}

/* A mark with a thin black edge, so it reads over bright scenes (the X70's mark). */
static void mark(int x0, int y0, int x1, int y1, unsigned int colour)
{
    rect(x0 - EDGE, y0 - EDGE, x1 + EDGE, y1 + EDGE, BLACK, 100);
    rect(x0, y0, x1, y1, colour, 100);
}

static unsigned int length(const char *text)
{
    unsigned int n = 0;
    while (text[n]) ++n;
    return n;
}

/* One line of text as a stock text object (the type lib/menu's labels draw as): its left edge at x,
 * its top at y, both canvas pixels. */
static void text_at(int x, int y, const char *string, unsigned int colour, int font)
{
    unsigned char *object;
    unsigned int *style;
    if (!(object = next_object())) return;
    object[OBJECT_TYPE] = TEXT_OBJECT;
    *(unsigned int *)(object + OBJECT_TEXT) = (unsigned int)string;
    put16(object, OBJECT_X, x);
    put16(object, OBJECT_Y, y);
    put16(object, OBJECT_OFFSET, 0);
    put16(object, OBJECT_OFFSET + 2, 0);
    style = (unsigned int *)(object + OBJECT_STYLE);
    style[0] = (unsigned int)font << 16, style[1] = (unsigned int)font, style[2] = (unsigned int)font, style[3] = 0, style[4] = 0xf;
    style[5] = (colour << 8) | 100;        /* +0x3c alpha 100, b, g, r */
    osd_line_object_draw(object);
}

/* One line of text centered on x (X70 coordinates), its top at y, with a black backing behind it. */
static void draw_text(int x, int y, const char *string, unsigned int colour, int backing)
{
    int half = (int)length(string) * TEXT_ADVANCE / 2 + 4;
    if (backing) rect(x - half, y + 2, x + half, y + FONT + 6, BLACK, (unsigned int)backing);
    text_at(sx(x) - (int)length(string) * TEXT_ADVANCE / 2, sy(y), string, colour, FONT);
}

static void draw_item(unsigned int item)
{
    static const char *const names[TONE_CURVE_ITEMS] = {"HIGHLIGHTS", "SHADOWS"};
    int centre = tone_curve_column_centre(item), selected = (int)item == tone_curve.selected;
    int value = tone_curve.value[item], unit = TONE_CURVE_UNIT, k, y, half;
    if (selected) mark(centre - 140, TONE_CURVE_NAME_Y + 2, centre + 140, TONE_CURVE_NAME_Y + 40, WHITE);
    draw_text(centre, TONE_CURVE_NAME_Y, names[item], selected ? BLACK : WHITE, selected ? 0 : TEXT_BACKING);
    tone_curve_value_text_units(value_tone_curve_text[item], value, unit);
    if (item == 0 && film_bakes_highlight()) {     /* the film's HIGHLIGHT -1, whatever the stock value is */
        const char *film = LEICA_X_FILM_SCREEN_HIGHLIGHT;
        char *out = value_tone_curve_text[0];
        while (*film && out < value_tone_curve_text[0] + sizeof value_tone_curve_text[0] - 1) *out++ = *film++;
        *out = 0;
    }
    draw_text(centre + 56, TONE_CURVE_VALUE_Y, value_tone_curve_text[item], WHITE, TEXT_BACKING);
    /* Edges first, so a tick's edge never covers the line. */
    rect(centre - 1 - EDGE, TONE_CURVE_SCALE_TOP - EDGE, centre + 1 + EDGE, TONE_CURVE_SCALE_BOTTOM + EDGE, BLACK, 100);
    for (k = XPP_TONE_CURVE_MIN; k <= XPP_TONE_CURVE_MAX; ++k) {
        y = tone_curve_tick_y(k), half = k ? 10 : 18;
        rect(centre - half - EDGE, y - 1 - EDGE, centre + half + EDGE, y + 1 + EDGE, BLACK, 100);
    }
    rect(centre - 1, TONE_CURVE_SCALE_TOP, centre + 1, TONE_CURVE_SCALE_BOTTOM, WHITE, 100);
    for (k = XPP_TONE_CURVE_MIN; k <= XPP_TONE_CURVE_MAX; ++k) {
        y = tone_curve_tick_y(k), half = k ? 10 : 18;
        rect(centre - half, y - 1, centre + half, y + 1, WHITE, 100);
    }
    y = tone_curve_tick_y_units(value, unit);       /* a half step sits between two ticks */
    if (value > XPP_TONE_CURVE_MAX * unit) y -= 18; /* a stock value above the scale (Q menu +3/+4): past its top */
    else if (value < XPP_TONE_CURVE_MIN * unit) y += 18;
    mark(centre - 26, y - 7, centre + 26, y + 7, selected ? ACCENT : WHITE);
    if (tone_curve.locked[item])     /* an item stock locks, as stock greys its row: dimmed */
        rect(centre - 150, TONE_CURVE_NAME_Y, centre + 150, TONE_CURVE_SCALE_BOTTOM + 10, BLACK, 60);
}

/* ---- The RAW CONVERSION editor's page (XPP_STILL_RAW_CONVERSION): stock's title bar, list panel
 * and footer, redrawn with this mod's two scales (geometry in the enum above). ---- */
#ifdef XPP_STILL_RAW_CONVERSION
static int raw_column(unsigned int item) { return item ? RAW_COLUMN_1 : RAW_COLUMN_0; }

static int raw_tick_y_units(int value, int unit)
{
    if (value < XPP_TONE_CURVE_MIN * unit) value = XPP_TONE_CURVE_MIN * unit;
    if (value > XPP_TONE_CURVE_MAX * unit) value = XPP_TONE_CURVE_MAX * unit;
    return RAW_SCALE_TOP + (RAW_SCALE_BOTTOM - RAW_SCALE_TOP) * (XPP_TONE_CURVE_MAX * unit - value) /
        ((XPP_TONE_CURVE_MAX - XPP_TONE_CURVE_MIN) * unit);
}

/* A rounded rectangle (the panel, the footer pill and its glyph pills) as type-7 rectangles: a middle
 * band and stepped corner rows, `step` rows per band. */
static void round_rect(int x0, int y0, int x1, int y1, int radius, int step, unsigned int colour)
{
    int row, band, k, d, inset;
    pixel_rect(x0, y0 + radius, x1, y1 - radius, colour, 100);
    for (row = 0; row < radius; row += step) {
        band = row + step < radius ? row + step : radius;
        d = 2 * radius - 2 * row - 1;       /* twice the row's distance from the corner circle's centre */
        for (k = radius - 1; k > 0; --k)
            if (4 * k * k + d * d <= 4 * radius * radius) break;
        inset = radius - k;
        pixel_rect(x0 + inset, y0 + row, x1 - inset, y0 + band, colour, 100);
        pixel_rect(x0 + inset, y1 - band, x1 - inset, y1 - row, colour, 100);
    }
}

static void draw_raw_axis(unsigned int item)
{
    static const char *const names[TONE_CURVE_ITEMS] = {"HIGHLIGHTS", "SHADOWS"};
    int centre = raw_column(item), selected = (int)item == tone_curve.selected;
    int x0 = centre - RAW_BAR_HALF, x1 = centre + RAW_BAR_HALF;
    int value = tone_curve.value[item], unit = TONE_CURVE_UNIT, k, y, half;
    if (selected) pixel_rect(x0, RAW_AXIS_Y, x1, RAW_AXIS_Y + RAW_AXIS_H, WHITE, 100);
    text_at(centre - (int)length(names[item]) * RAW_TEXT_ADVANCE / 2, RAW_AXIS_Y + 5, names[item],
            selected ? BLACK : ROW_GREY, RAW_TEXT_FONT);
    tone_curve_value_text_units(value_tone_curve_text[item], value, unit);
    y = raw_tick_y_units(value, unit);      /* a half step sits between two ticks */
    {   /* The value beside its marker; a wide label ("+0.5") is pulled back so it stays inside the panel. */
        int span = (int)length(value_tone_curve_text[item]) * TEXT_ADVANCE;
        int x = centre + RAW_VALUE_DX;
        if (x + span > RAW_PANEL_X1 - RAW_VALUE_EDGE) x = RAW_PANEL_X1 - RAW_VALUE_EDGE - span;
        text_at(x, y - RAW_VALUE_DY, value_tone_curve_text[item], WHITE, RAW_TEXT_FONT);
    }
    pixel_rect(centre - 1, RAW_SCALE_TOP, centre + 1, RAW_SCALE_BOTTOM, WHITE, 100);
    for (k = XPP_TONE_CURVE_MIN; k <= XPP_TONE_CURVE_MAX; ++k) {
        y = raw_tick_y_units(k * unit, unit), half = k ? RAW_TICK_HALF : RAW_TICK_ZERO;
        pixel_rect(centre - half, y - 1, centre + half, y + 1, WHITE, 100);
    }
    y = raw_tick_y_units(value, unit);
    pixel_rect(centre - RAW_MARK_HALF, y - 7, centre + RAW_MARK_HALF, y + 7, selected ? ACCENT : WHITE, 100);
    if (tone_curve.locked[item])            /* an axis stock locks: dimmed, as stock greys its row */
        pixel_rect(x0, RAW_AXIS_Y, x1, RAW_SCALE_BOTTOM + 10, BLACK, 60);
}

/* The footer pill in stock's geometry (x 24 to the content's end, y 407..456, rounded ends) and its
 * glyph pills (63x30 on the panel, x 23/…): OK SET and BACK CANCEL. */
static void draw_raw_footer(void)
{
    static const char *const glyph[TONE_CURVE_ITEMS] = {"OK", "BACK"};
    static const char *const caption[TONE_CURVE_ITEMS] = {"SET", "CANCEL"};
    int i, x = RAW_GLYPH_X, pill[TONE_CURVE_ITEMS], cap[TONE_CURVE_ITEMS], end = 0;
    for (i = 0; i < TONE_CURVE_ITEMS; ++i) {
        pill[i] = x;
        cap[i] = x + RAW_GLYPH_W + RAW_FOOTER_GAP;
        end = cap[i] + (int)length(caption[i]) * RAW_FOOTER_ADVANCE;
        x = end + RAW_FOOTER_GROUP;
    }
    round_rect(RAW_FOOTER_X0, RAW_FOOTER_Y0, end + RAW_FOOTER_PAD, RAW_FOOTER_Y1, RAW_FOOTER_RADIUS, 4, FOOTER_BLACK);
    for (i = 0; i < TONE_CURVE_ITEMS; ++i) {
        round_rect(pill[i], RAW_GLYPH_Y, pill[i] + RAW_GLYPH_W, RAW_GLYPH_Y + RAW_GLYPH_H, 13, 2, WHITE);
        text_at(pill[i] + (RAW_GLYPH_W - (int)length(glyph[i]) * RAW_GLYPH_ADVANCE) / 2, RAW_GLYPH_Y + 4,
                glyph[i], BLACK, RAW_GLYPH_FONT);
        text_at(cap[i], RAW_GLYPH_Y - 2, caption[i], WHITE, RAW_FOOTER_FONT);
    }
}

/* Stock's converter page under the panel: the frame's black, its left rail (stock x 24..44), the
 * lighter top edge and top band, the grey backdrop, the bottom band, the black title bar and the
 * black image window. Stock shows the ◀ arrow beside the window on the list page only, not while a
 * picker is up (grain-picker.png), so this page has none. */
static void draw_raw_page(void)
{
    pixel_rect(0, 0, canvas_w, canvas_h, BLACK, 100);                    /* the frame beyond the page */
    pixel_rect(RAW_RAIL_X0, 0, RAW_RAIL_X1, RAW_EDGE_Y, PAGE_EDGE, 100);
    pixel_rect(RAW_RAIL_X0, RAW_EDGE_Y, RAW_RAIL_X1, RAW_BAND_Y, PAGE_RAIL_TOP, 100);
    pixel_rect(RAW_RAIL_X0, RAW_BAND_Y, RAW_RAIL_X1, RAW_RAIL_BOTTOM_Y, PAGE_RAIL, 100);
    pixel_rect(RAW_RAIL_X0, RAW_RAIL_BOTTOM_Y, RAW_RAIL_X1, canvas_h, PAGE_BOTTOM, 100);
    pixel_rect(RAW_RAIL_X1, 0, canvas_w, RAW_EDGE_Y, PAGE_EDGE, 100);
    pixel_rect(RAW_RAIL_X1, RAW_EDGE_Y, canvas_w, RAW_BAND_Y, PAGE_BAND, 100);
    pixel_rect(RAW_RAIL_X1, RAW_BAND_Y, canvas_w, RAW_FOOT_Y, PAGE_GREY, 100);
    pixel_rect(RAW_RAIL_X1, RAW_FOOT_Y, canvas_w, canvas_h, PAGE_BOTTOM, 100);
    pixel_rect(RAW_TITLE_X0, RAW_TITLE_Y0, RAW_TITLE_X1, RAW_TITLE_Y1, BLACK, 100);
    pixel_rect(RAW_WINDOW_X0, RAW_WINDOW_Y0, RAW_WINDOW_X1, RAW_WINDOW_Y1, BLACK, 100);
}

/* Stock's title bar: the black band, the 198-grey RAW badge and the title text, as list-first.png. */
static void draw_raw_title(void)
{
    round_rect(RAW_BADGE_X0, RAW_BADGE_Y0, RAW_BADGE_X1, RAW_BADGE_Y1, 5, 2, TITLE_GREY);
    text_at((RAW_BADGE_X0 + RAW_BADGE_X1 - 3 * (RAW_BADGE_FONT * 5 / 8)) / 2, RAW_BADGE_Y0 + 4,
            "RAW", BLACK, RAW_BADGE_FONT);
    text_at(RAW_TITLE_X, RAW_TITLE_Y, "RAW CONVERSION", TITLE_GREY, RAW_TITLE_FONT);
}

static void draw_raw_editor(void)
{
    unsigned int item;
    draw_raw_page();
    draw_raw_title();
    round_rect(RAW_PANEL_X0, RAW_PANEL_Y0, RAW_PANEL_X1, RAW_PANEL_Y1, RAW_PANEL_RADIUS, 1, PANEL);
    text_at(RAW_HEADING_X, RAW_HEADING_Y, "TONE CURVE", WHITE, RAW_TEXT_FONT);
    for (item = 0; item < TONE_CURVE_ITEMS; ++item) draw_raw_axis(item);
    draw_raw_footer();
}
#endif

/* The shooting screen, not a menu or Q over it, and not another mode. */
static int on_shooting_screen(void) { return ui_mode == MODE_REC && !menu_open; }

/* The screen is lib/menu/screen-overlays' foreground painter: its pass hooks the entry of screen_draw_finish
 * (overlay_draw_active_aux_text; both stock screen-draw dispatchers call it after the screen's view draws), runs
 * stock's aux text, then this, so the screen's objects go in on top. Shared with other mods' passive overlays
 * (recipes' TRYING banner), which are skipped while the screen is visible. */
static int screen_visible(void)
{
    if (focal_owner) return 0;
#ifdef XPP_STILL_RAW_CONVERSION
    if (raw_tone_parent)
        return tone_curve.open && ui_mode == MODE_PLAY && xpp_menu_current_table() == raw_tone_parent;
#endif
    return tone_curve.open && on_shooting_screen();
}
static void screen_draw(void)
{
    int rotation;
    if (!screen_visible()) return;
    canvas_w = (int)canvas16(2), canvas_h = (int)canvas16(6);
    if (canvas_w <= 0 || canvas_h <= 0) return;
    used = 0;
    rotation = osd_rotation_get();
    if (rotation) osd_rotation_set(0);       /* canvas coordinates, as lib/framing's rectangles */
#ifdef XPP_STILL_RAW_CONVERSION
    if (raw_tone_parent)
        draw_raw_editor();
    else
#endif
    {
        draw_item(0);
        draw_item(1);
        draw_text(320, TONE_CURVE_TITLE_Y, "TONE CURVE", WHITE, 100);   /* above the info bar, which stock draws on top */
    }
    if (rotation) osd_rotation_set(rotation);
    tone_curve.onscreen = 1;
    tone_curve.objects = used;
    ++tone_curve.draws;
}
/* Called by start() (and by the scenario, which runs no inits). */
__attribute__((used, noinline)) int tone_curve_screen_register(void) { return x70_screen_overlay_register_foreground(screen_draw, screen_visible); }

/* No screen request of its own: stock draws the shooting screen again several times a second (its live
 * information; emulator: about 4 screen draws a second with no key), and each draw takes the screen's
 * current values. A shooting-screen request sent from here (ui_screen_request_send, as lib/menu redraws
 * a menu page) left stock ignoring keys after the screen closed (emulator, card tc70 C). */
static void redraw_open(void) {}
static void request_redraw(void) {}

#ifdef XPP_TONE_CURVE_BACK_TO_MENU
/* The REC idle state's handler (app machine 70, state 4) asks rec_key_action for the action of the key
 * click the `ui` task just finished: 56 SETPARAM_ACCEPT, from DISP/BACK (stock changes the display layout), 57 MENU/OK (stock
 * opens the menu: state 27, where its cursor was). The screen's closing DISP/BACK: its press is taken
 * (back_to_menu 1; a press stock acts on makes that state refuse the menu), its release goes on to stock
 * (back_to_menu 2), and the idle state's next query, for that release, is answered 57 once: stock opens the
 * menu as after a MENU/OK click. Any later key press clears it. Every other caller and call runs stock. */
enum { ACTION_SETPARAM_ACCEPT = 56, ACTION_MENU_COMMON_START = 57 };
extern char rec_idle_action_return[];
static volatile unsigned int back_to_menu;
void rec_key_action_hook_stock(void);
typedef unsigned int rec_key_action_fn(void);
int rec_key_action_hook(unsigned int *args)
{
    unsigned int action;
    if (back_to_menu != 2 || args[-1] != (unsigned int)rec_idle_action_return) return 0;
    action = FM_ENTRY_ARGS_STOCK(rec_key_action_hook, rec_key_action_fn)();   /* stock's own bookkeeping */
    (void)action;
    back_to_menu = 0;
    ++tone_curve.requests;          /* menus asked for by DISP/BACK */
    args[0] = ACTION_MENU_COMMON_START;
    return 1;
}
FM_HOOK_ENTRY_ARGS(rec_key_action, rec_key_action_hook);
#endif

static void close_screen(void)
{
    tone_curve.open = 0;
    tone_curve.owned = 0;
    close_popup();              /* the row's summary labels */
}

/* Keep the values shown (they are applied already, or queued) and close. */
static void keep(void)
{
    request_flush();            /* only if a value is still unapplied (refused before) */
    ++tone_curve.oks;
    close_screen();
    /* No redraw request here: stock acts on the key that closed the screen (MENU/OK opens the menu, and
     * a shooting-screen request sent meanwhile canceled that in the emulator); its next screen draw
     * leaves the screen out. */
}

/* The canonical key of a press the screen handles, 0 for any other event. */
static unsigned int screen_key(unsigned int code)
{
    switch (code) {
    case KEY_OK: case KEY_UP: case KEY_DOWN: case KEY_LEFT: case KEY_RIGHT: case KEY_BACK: return code;
    case LEVER_UP: return KEY_UP;
    case LEVER_DOWN: return KEY_DOWN;
    case LEVER_LEFT: return KEY_LEFT;
    case LEVER_RIGHT: return KEY_RIGHT;
    default: return code >= LEVER_FIRST && code <= LEVER_LAST ? LEVER_FIRST : 0;   /* diagonals: taken */
    }
}

/* lib/menu key filter, on every event of the `ui` task in REC, PLAY and the set-up modes. */
int tone_curve_key(unsigned int code, unsigned int operation, unsigned int phase)
{
    unsigned int key, bit, i;
    int value;
    (void)operation;
    if (focal_owner) return 0;
    key = screen_key(code);
    bit = code < 32 ? 1u << code : code >= LEVER_FIRST && code <= LEVER_LAST ? 1u << (code - LEVER_FIRST + 16) : 0;
    if (phase != X70_MENU_KEY_PRESS && bit && (tone_curve.owned & bit)) {   /* a press the screen took */
        if (phase == X70_MENU_KEY_RELEASE) tone_curve.owned &= ~bit;
        else if (tone_curve.open && (key == KEY_UP || key == KEY_DOWN)) {
#ifdef XPP_STILL_RAW_CONVERSION
            if (!raw_tone_parent)
#endif
                goto change;
        }   /* auto-repeat */
        return 1;
    }
    if (!tone_curve.open) {
#ifdef XPP_TONE_CURVE_BACK_TO_MENU
        if (back_to_menu == 1 && code == KEY_BACK && phase != X70_MENU_KEY_PRESS) {
            /* The release (and any repeat) goes on to stock as MENU/OK like its press (the `ui` task's
             * menu opens on that event); the REC idle state's next query is answered 57. */
            if (phase == X70_MENU_KEY_RELEASE) back_to_menu = 2;
            return X70_MENU_KEY_TO_STOCK(KEY_OK);
        }
#endif
        if (phase == X70_MENU_KEY_PRESS) {
#ifdef XPP_TONE_CURVE_BACK_TO_MENU
            /* A later key press (not the ~30 system events a second, which come with the press phase too):
             * the closing DISP/BACK's action is over. */
            if (code < X70_MENU_KEY_NOTIFICATION_MIN) back_to_menu = 0;
#endif
            refresh_summary();
#ifdef XPP_TONE_CURVE_QUICK
            if (quick_dial(code) && xpp_menu_quick_selected(&FM_ToneCurve_quick)) {
                quick_axis = code == QUICK_REAR_LEFT || code == QUICK_REAR_RIGHT;
                quick_step(code == QUICK_FRONT_LEFT || code == QUICK_REAR_LEFT ? 1 : -1);
                return 1;
            }
#endif
        }
#ifdef XPP_TONE_CURVE_QUICK
        /* The tile's dial detents are its own: stock never sees any phase of them. */
        else if (quick_dial(code) && xpp_menu_quick_selected(&FM_ToneCurve_quick))
            return 1;
#endif
        return 0;
    }
#ifdef XPP_STILL_RAW_CONVERSION
    if (raw_tone_parent) {
        if (ui_mode != MODE_PLAY || xpp_menu_current_table() != raw_tone_parent) {
            raw_tone_parent = 0;
            tone_curve.open = 0;
            return 0;
        }
        if (phase != X70_MENU_KEY_PRESS || !key || !bit)
            return 0;
        if (key == KEY_OK || key == KEY_BACK) {
            if (key == KEY_OK)
                raw_tone_commit();
            raw_tone_parent = 0;
            tone_curve.open = 0;
        } else if (key == KEY_LEFT || key == KEY_RIGHT) {
            unsigned int axis = key == KEY_RIGHT;
            if (!tone_curve.locked[axis])
                tone_curve.selected = (int)axis;
        } else if (key == KEY_UP || key == KEY_DOWN) {
            unsigned int axis = (unsigned int)tone_curve.selected;
            if (!tone_curve.locked[axis])
                tone_curve.value[axis] = tone_curve_step_units(tone_curve.value[axis],
                    key == KEY_UP ? 1 : -1, TONE_CURVE_UNIT);
        }
        tone_curve.owned |= bit;
        x70_menu_redraw();
        return 1;
    }
#endif
    if (ui_mode != MODE_REC || (tone_curve.onscreen && menu_open)) {   /* the screen's context ended */
        ++tone_curve.leaves;
        keep();
        return 0;
    }
    if (!menu_open) tone_curve.onscreen = 1;       /* on the shooting screen (drawn or not) */
    if (phase != X70_MENU_KEY_PRESS) { ++tone_curve.passes; return 0; }   /* a key pressed before */
    ++tone_curve.keys;
    if (code == KEY_S1 || code == KEY_S2 || code == KEY_POWER) {   /* keep, and stock takes the key */
        ++tone_curve.halfs;
        keep();
        return 0;
    }
    if (!key || !bit) { ++tone_curve.passes; return 0; }
    if (key == KEY_OK) {                        /* keep; stock opens the menu again */
        keep();
        return 0;
    }
    tone_curve.owned |= bit;
    switch (key) {
    case KEY_LEFT: case KEY_RIGHT:
        i = key == KEY_LEFT ? 0 : 1;
        if (!tone_curve.locked[i] && tone_curve.selected != (int)i) {
            tone_curve.selected = (int)i;
            request_redraw();
        }
        return 1;
    case KEY_BACK:                              /* the opening values again */
        for (i = 0; i < TONE_CURVE_ITEMS; ++i) tone_curve.value[i] = tone_curve.initial[i];
        ++tone_curve.cancels;
        request_flush();
        close_screen();
#ifdef XPP_TONE_CURVE_BACK_TO_MENU
        /* The press is taken (stock acting on a DISP/BACK press changes what its REC idle state checks before it
         * opens the menu: emulator, a 57 answered for that click then opened nothing); the release goes on. */
        tone_curve.owned = 0;
        back_to_menu = 1;
        return X70_MENU_KEY_TO_STOCK(KEY_OK);   /* stock's `ui` task sees MENU/OK: it opens the menu */
#else
        tone_curve.owned = bit;                 /* its release stays with the screen: the shooting screen */
        return 1;
#endif
    case KEY_UP: case KEY_DOWN:
        goto change;
    default:
        return 1;                               /* lever diagonals */
    }
change:
    i = (unsigned int)tone_curve.selected;
    if (tone_curve.locked[i]) return 1;
    value = tone_curve_step_units(tone_curve.value[i], key == KEY_UP ? 1 : -1, TONE_CURVE_UNIT);   /* 0.5 with tone-steps */
    if (value != tone_curve.value[i]) {
        tone_curve.value[i] = value;
        ++tone_curve.changes;
        request_flush();                        /* applies, then draws the screen again */
    }
    return 1;
}

/* MENU/OK or RIGHT on the row: read the stock values, open the screen and pass the press to stock
 * as DISP/BACK, which closes the menu to the shooting screen. */
static int activate(const struct x70_menu_item *item, int event)
{
    unsigned int i;
    (void)item, (void)event;
    for (i = 0; i < TONE_CURVE_ITEMS; ++i) {
        tone_curve.value[i] = tone_curve.initial[i] = tone_curve.published[i] = tone_curve_read(i);
        tone_curve.locked[i] = tone_curve_locked(i);
    }
    if (tone_curve.locked[0] && tone_curve.locked[1]) return 1;   /* nothing to change: consume */
    (void)FM_Input_keyFilterRegister(tone_curve_key);
#ifdef XPP_TONE_CURVE_BACK_TO_MENU
    back_to_menu = 0;
#endif
    tone_curve.selected = tone_curve.locked[0] ? 1 : 0;
    tone_curve.owned = 0;
    tone_curve.onscreen = 0;
    tone_curve.open = 1;
    ++tone_curve.opens;
    return X70_MENU_KEY_TO_STOCK(KEY_BACK);
}

static int current(const struct x70_menu_item *item) { (void)item; return 0; }
/* lib/menu takes an item as a value row only with an apply; the screen applies, not a chooser (a Q or Fn
 * chooser this row is assigned to shows the summary and changes nothing). */
static void no_apply(const struct x70_menu_item *item, unsigned int index) { (void)item, (void)index; }
static const struct x70_menu_choices choices = {count, label, current, no_apply, 0};
/* ---- Focal's page (focalized-ui/xt20_tone_curve.c), the same state machine ----
 *
 * The screen above draws stock OSD objects and owns the keys through lib/menu's filter. Focal draws its
 * own page over live view, so it owns the keys itself and calls these: it reads the values, steps one
 * axis, keeps, or restores the opening values. Every change takes the same path as the screen's
 * (stock apply on the `ui` task, then the live-view publication), and nothing here touches stock's
 * menu or its own key filter. */
int tone_curve_xpp_open(void)
{
    unsigned int i;
    if (tone_curve.open) return 0;
    for (i = 0; i < TONE_CURVE_ITEMS; ++i) {
        tone_curve.value[i] = tone_curve.initial[i] = tone_curve.published[i] = tone_curve_read(i);
        tone_curve.locked[i] = tone_curve_locked(i);
    }
    if (tone_curve.locked[0] && tone_curve.locked[1]) return 0;
    tone_curve.selected = tone_curve.locked[0] ? 1 : 0;
    tone_curve.owned = 0;
    tone_curve.onscreen = 0;
#ifdef XPP_TONE_CURVE_BACK_TO_MENU
    back_to_menu = 0;
#endif
    focal_owner = 1;
    tone_curve.open = 1;
    ++tone_curve.opens;
    return 1;
}

int tone_curve_xpp_is_open(void) { return tone_curve.open; }
int tone_curve_xpp_selected(void) { return tone_curve.selected; }
int tone_curve_xpp_value(unsigned int item)
{
    return item < TONE_CURVE_ITEMS ? tone_curve.value[item] : 0;
}
int tone_curve_xpp_locked(unsigned int item)
{
    return item < TONE_CURVE_ITEMS ? tone_curve.locked[item] : 1;
}
int tone_curve_xpp_min(void) { return XPP_TONE_CURVE_MIN; }
int tone_curve_xpp_max(void) { return XPP_TONE_CURVE_MAX; }
int tone_curve_xpp_unit(void) { return TONE_CURVE_UNIT; }
void tone_curve_xpp_value_text(char *out, int value)
{
    tone_curve_value_text_units(out, value, TONE_CURVE_UNIT);
}
const char *tone_curve_xpp_name(unsigned int item)
{
    static const char *const names[TONE_CURVE_ITEMS] = {"HIGHLIGHTS", "SHADOWS"};
    return item < TONE_CURVE_ITEMS ? names[item] : "";
}

int tone_curve_xpp_select(unsigned int item)
{
    if (!tone_curve.open || item >= TONE_CURVE_ITEMS || tone_curve.locked[item] ||
        tone_curve.selected == (int)item) return 0;
    tone_curve.selected = (int)item;
    return 1;
}

/* One step of `item` (UP +1, DOWN -1, in half units with tone-steps): applied at once, live view follows. */
int tone_curve_xpp_step(unsigned int item, int delta)
{
    int value;
    if (!tone_curve.open || item >= TONE_CURVE_ITEMS || tone_curve.locked[item] || !delta) return 0;
    value = tone_curve_step_units(tone_curve.value[item], delta, TONE_CURVE_UNIT);
    if (value == tone_curve.value[item]) return 0;
    tone_curve.value[item] = value;
    ++tone_curve.changes;
    request_flush();
    return 1;
}

int tone_curve_xpp_keep(void)
{
    if (!tone_curve.open) return 0;
    keep();
    return 1;
}

int tone_curve_xpp_cancel(void)
{
    unsigned int i;
    if (!tone_curve.open) return 0;
    for (i = 0; i < TONE_CURVE_ITEMS; ++i) tone_curve.value[i] = tone_curve.initial[i];
    ++tone_curve.cancels;
    request_flush();
    close_screen();
    return 1;
}

/* Whether `key` is this mod's row, so the screen (Focal's page or stock's) is what the row opens. */
int tone_curve_xpp_row(unsigned int key)
{
    return key && (unsigned int)xpp_menu_item_row_key(&tone_curve_item) == key;
}

#else
/* ---- The two-row popup (the earlier X100F port; XPP_TONE_CURVE_SCREEN off) ---- */
static void redraw_open(void) { x70_menu_redraw(); }

/* lib/menu key filter, on every event of the `ui` task in REC, PLAY and the set-up modes. */
int tone_curve_key(unsigned int code, unsigned int operation, unsigned int phase)
{
    unsigned int i, staged;
    int value;
    (void)operation;
    /* A focus stick's own LEFT/RIGHT events (target XPP_MENU_STICK_*: the X-E3's, the X-S10's lever) step
     * the selected axis as LEFT/RIGHT do. */
#ifdef XPP_MENU_STICK_LEFT
    unsigned int stick_edit = 0;
    if (code == XPP_MENU_STICK_LEFT || code == XPP_MENU_STICK_RIGHT) {
        code = code == XPP_MENU_STICK_LEFT ? KEY_LEFT : KEY_RIGHT;
        stick_edit = 1u << code;
        /* The press that opened the popup belongs to stock. Pair only presses
         * the editor itself received, even if the popup closed in the meantime. */
        if (phase != X70_MENU_KEY_PRESS) {
            if (!(tone_curve.owned & stick_edit)) return 0;
            if (phase == X70_MENU_KEY_RELEASE) {
                tone_curve.owned &= ~stick_edit;
                return 1;
            }
            if (!tone_curve.open) return 1;
        }
    }
#endif
    if (!tone_curve.open) {
        if (phase == X70_MENU_KEY_PRESS) {
            refresh_summary();
#ifdef XPP_TONE_CURVE_QUICK
            if (quick_dial(code) && xpp_menu_quick_selected(&FM_ToneCurve_quick)) {
                quick_axis = code == QUICK_REAR_LEFT || code == QUICK_REAR_RIGHT;
                quick_step(code == QUICK_FRONT_LEFT || code == QUICK_REAR_LEFT ? 1 : -1);
                return 1;
            }
#endif
        }
#ifdef XPP_TONE_CURVE_QUICK
        /* The tile's dial detents are its own: stock never sees any phase of them. */
        else if (quick_dial(code) && xpp_menu_quick_selected(&FM_ToneCurve_quick))
            return 1;
#endif
        return 0;
    }
    if (!xpp_menu_item_staged(&tone_curve_item, &staged)) {   /* stock left the popup */
        close_popup();
        return 0;
    }
    ++tone_curve.keys;
    switch (code) {
    case KEY_LEFT: case KEY_RIGHT:
        if (phase == X70_MENU_KEY_RELEASE) return 1;
#ifdef XPP_MENU_STICK_LEFT
        tone_curve.owned |= stick_edit;
#endif
        i = (unsigned int)tone_curve.selected;
        if (tone_curve.locked[i]) return 1;
        value = tone_curve_step_units(tone_curve.value[i], code == KEY_RIGHT ? 1 : -1, TONE_CURVE_UNIT);
        if (value != tone_curve.value[i]) {
            tone_curve.value[i] = value;
            ++tone_curve.changes;
            request_flush();
        }
        return 1;
    case KEY_OK:
        if (phase != X70_MENU_KEY_PRESS) return 0;
        ++tone_curve.oks;
        request_flush();        /* only if a value is still unapplied (refused before) */
        close_popup();
        return 0;               /* stock commits and closes the popup */
    case KEY_BACK:
        if (phase != X70_MENU_KEY_PRESS) return 0;
        for (i = 0; i < TONE_CURVE_ITEMS; ++i) tone_curve.value[i] = tone_curve.initial[i];
        ++tone_curve.cancels;
        request_flush();
        close_popup();
        return 0;               /* stock closes the popup and returns the bank to its checkpoint */
    default:
        return 0;               /* UP/DOWN: stock's cursor (apply below picks the row) */
    }
}

/* MENU/OK or RIGHT on the row: read the stock values, then let stock open the popup. */
static int activate(const struct x70_menu_item *item, int event)
{
    unsigned int i;
    (void)item, (void)event;
    for (i = 0; i < TONE_CURVE_ITEMS; ++i) {
        tone_curve.value[i] = tone_curve.initial[i] = tone_curve.published[i] = tone_curve_read(i);
        tone_curve.locked[i] = tone_curve_locked(i);
    }
    if (tone_curve.locked[0] && tone_curve.locked[1]) return 1;   /* nothing to change: consume */
    (void)FM_Input_keyFilterRegister(tone_curve_key);
    tone_curve.selected = tone_curve.locked[0] ? 1 : 0;
    tone_curve.open = 1;
    ++tone_curve.opens;
    relabel();
    return -1;
}

static int current(const struct x70_menu_item *item) { (void)item; return tone_curve.open ? tone_curve.selected : 0; }
/* Stock's cursor move in the popup (lib/menu's staged preview): the row LEFT/RIGHT change. */
static void select_row(const struct x70_menu_item *item, unsigned int index)
{
    (void)item;
    if (tone_curve.open && index < TONE_CURVE_ITEMS) tone_curve.selected = (int)index;
}
static const struct x70_menu_choices choices = {count, label, current, select_row, 0};
#endif

/* While the built-in LEICA X film is selected its HIGHLIGHT -1 is baked in: the row's summary reads "H-1 (SIM) S<shadow>",
 * dimmed, computed as the row is drawn (nothing is read from or written to a setting). The screen is not touched. */
#ifdef XPP_MENU_DRAW_LABEL
static const char *draw_label(const struct x70_menu_item *item, unsigned int index, int *dim)
{
    static char shown[XPP_MENU_LABEL + 16];
    const char *summary = tone_curve_text[index < TONE_CURVE_ITEMS ? index : 0], *s = summary;
    char *out = shown;
    (void)item;
    if (!xpp_film_leica_x_selected || !xpp_film_leica_x_selected() || tone_curve.open)
        return 0;
    while (*s && !(s[0] == ' ' && s[1] == 'S')) ++s;         /* the summary's " S<shadow>" */
    for (const char *h = LEICA_X_FILM_TONE_H; *h; ) *out++ = *h++;
    while (*s && out < shown + sizeof shown - 1) *out++ = *s++;
    *out = 0;
    *dim = 1;
    return shown;
}
#endif
X70_MENU_ITEM(tone_curve_item, VALUE) = {
    .parent = &ui_shooting_menu_node, .key = 0x190, .label = "TONE CURVE",
    .dynamic_choices = &choices, .choice_capacity = TONE_CURVE_ITEMS, .activate = activate,
#ifdef XPP_TONE_CURVE_QUICK
    .icon_resource = XPP_TONE_CURVE_QUICK_ICON,
#ifdef XPP_MENU_STICK_EVENTS
    .assignment_exclusions = XPP_MENU_EXCLUDE_FN | XPP_MENU_EXCLUDE_Q,
#else
    .assignment_exclusions = XPP_MENU_EXCLUDE_Q,
#endif
#endif
#ifdef XPP_MENU_DRAW_LABEL
    .draw_label = draw_label,
#endif
#ifndef XPP_TONE_CURVE_SCREEN
    .setup_after_key = XPP_MENU_SETUP_AFTER_KEY(XPP_TONE_CURVE_ROW_HIGHLIGHT),
#endif
};


#ifdef XPP_STILL_RAW_CONVERSION
static int FM_ToneCurve_openRaw(const struct xpp_menu_item *item, int event)
{
    (void)item;
    (void)event;
    if (ui_mode != MODE_PLAY || tone_curve.open)
        return 0;
    for (unsigned int axis = 0; axis < TONE_CURVE_ITEMS; ++axis) {
        tone_curve.initial[axis] = tone_curve.value[axis] = raw_tone_read(axis);
        tone_curve.locked[axis] =
            FM_ENTRY_ARGS_STOCK(menucom_request_hook, menucom_request_fn)(RAW_LIST_PROPERTY, raw_tone_row[axis]) == 2;
    }
    if (tone_curve.locked[0] && tone_curve.locked[1])
        return 0;
    tone_curve.selected = tone_curve.locked[0] ? 1 : 0;
    tone_curve.owned = 0;
    tone_curve.open = 1;
    raw_tone_parent = xpp_menu_current_table();
    x70_menu_redraw();
    return 0;
}

X70_MENU_ITEM(FM_ToneCurve_rawItem, VALUE) = {
    .parent = &xpp_menu_raw_conversion_node, .label = "TONE CURVE",
    .activate = FM_ToneCurve_openRaw, .setup_after_key = XPP_MENU_SETUP_AFTER_KEY(RAW_HIGHLIGHT_ROW),
    .assignment_exclusions = XPP_MENU_EXCLUDE_FN | XPP_MENU_EXCLUDE_Q,
};
#endif

/* lib/menu row rules: the stock HIGHLIGHT TONE and SHADOW TONE rows leave the I.Q. list, and the
 * TONE CURVE row is disabled while both stock rows are. */
static int grey(unsigned int property, unsigned int value)
{
    unsigned int key = xpp_menu_item_row_key(&tone_curve_item);
    return property == MENUCOM_ITEM && key && value == key && tone_curve_locked(0) && tone_curve_locked(1);
}
static int hide(unsigned int property, unsigned int value)
{
#ifdef XPP_STILL_RAW_CONVERSION
    if (property == RAW_LIST_PROPERTY)
        return value == RAW_HIGHLIGHT_ROW || value == RAW_SHADOW_ROW;
#endif
    return property == MENUCOM_ITEM && (value == TONE_CURVE_ROW_HIGHLIGHT || value == TONE_CURVE_ROW_SHADOW);
}
XPP_MENU_ROW_RULE(tone_curve_rows, grey, hide);

static void start(void)
{
    tone_curve.started = FM_Input_keyFilterRegister(tone_curve_key) == 0;
#ifdef XPP_TONE_CURVE_SCREEN
    if (tone_curve_screen_register()) tone_curve.started = 0;
#endif
}
X70_INIT_LATE(start);
