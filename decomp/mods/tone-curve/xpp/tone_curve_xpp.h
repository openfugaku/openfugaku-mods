/* TONE CURVE on the X-Processor Pro (x100f-212): state, stock facts and the value/text helpers
 * (values.c has no firmware calls, so tests/test_values.py compiles it on the host).
 */
#ifndef TONE_CURVE_XPP_H
#define TONE_CURVE_XPP_H

#define TONE_CURVE_ITEMS 2          /* 0 HIGHLIGHT, 1 SHADOW */
/* Stock values, whole steps: the HIGHLIGHT TONE / SHADOW TONE option rows (recmenu_highlight_table
 * 0xe70d24 and recmenu_shadow_table 0xe9d420, rows +0x10: keys 0..6) and setp_conv_tables[0x1ef]
 * / [0x1f0] (column 3, tenths: key 0 = 40 .. key 6 = -20), so key = 4 - value. */
#define TONE_CURVE_MIN (-2)          /* stock range: the keys and the values stock can hold */
#define TONE_CURVE_MAX 4
#define TONE_CURVE_KEY_ZERO 4
/* The screen's range (target-header switch): its scale and the steps UP/DOWN can make. A stock value
 * outside it (+3 or +4 set in the Q menu) is shown and can be stepped down, never up; UP never goes past
 * XPP_TONE_CURVE_MAX. Half steps and -4..+4 need new tone values (tone-steps), not a wider switch. */
#ifndef XPP_TONE_CURVE_MIN
#define XPP_TONE_CURVE_MIN (-2)
#endif
/* XPP_TONE_CURVE_STOCK_RANGE (a generated XP4 target's switch; its defines are unsigned, so it names no number):
 * the screen reaches stock's +4. */
#if defined(XPP_TONE_CURVE_STOCK_RANGE) && !defined(XPP_TONE_CURVE_MAX)
#define XPP_TONE_CURVE_MAX TONE_CURVE_MAX
#endif
#ifndef XPP_TONE_CURVE_MAX
#define XPP_TONE_CURVE_MAX 2
#endif
#if XPP_TONE_CURVE_MIN < TONE_CURVE_MIN || XPP_TONE_CURVE_MAX > TONE_CURVE_MAX || XPP_TONE_CURVE_MIN >= 0 || \
    XPP_TONE_CURVE_MAX <= 0
#error "XPP_TONE_CURVE_MIN..XPP_TONE_CURVE_MAX must lie in the stock -2..+4 and contain 0"
#endif
/* The I.Q. list's item keys of the stock rows (RECMENU_IMAGE_TBL 0xe70c20 rows: 0x1d -> HIGHLIGHT
 * TONE's table, 0x1e -> SHADOW TONE's). */
#ifndef XPP_TONE_CURVE_ROW_HIGHLIGHT
#define XPP_TONE_CURVE_ROW_HIGHLIGHT 0x1d
#define XPP_TONE_CURVE_ROW_SHADOW 0x1e
#endif
#define TONE_CURVE_ROW_HIGHLIGHT XPP_TONE_CURVE_ROW_HIGHLIGHT
#define TONE_CURVE_ROW_SHADOW XPP_TONE_CURVE_ROW_SHADOW

/* value/initial/published: the popup's values, those it opened with, those stock has (applied);
 * shown: the values in the list's label; locked: an axis stock (or a mod rule) disables.
 * Counters (tests and debugging): opens, keys read while open, changes, applies (stock applies),
 * flushes (batch runs), skipped (runs outside the menu modes), refused (batch requests the
 * mailbox refused), relabels, redraws, oks, cancels, closes. */
struct tone_curve_xpp {
    int open, selected, labelled, started;
    int value[TONE_CURVE_ITEMS], initial[TONE_CURVE_ITEMS], published[TONE_CURVE_ITEMS];
    int shown[TONE_CURVE_ITEMS], locked[TONE_CURVE_ITEMS];
    unsigned int opens, keys, changes, applies, flushes, skipped, refused;
    unsigned int relabels, redraws, oks, cancels, closes;
    /* The full screen (XPP_TONE_CURVE_SCREEN): onscreen once the shooting screen was seen with it open;
     * owned: bit n = key code n whose press the screen took (its repeats and release follow);
     * draws: screen draws that drew it; objects: OSD objects in the last one; leaves: closes
     * because the screen's context ended (ui mode or a menu); halfs: half-press keeps;
     * passes: events passed on while open; requests: menus asked for by DISP/BACK (rec_key_action answered 57 MENU_COMMON_START). */
    int onscreen;
    unsigned int owned, draws, objects, leaves, halfs, passes, requests;
    /* XPP_TONE_CURVE_PUBLISH: publishes = rec_setparam calls after an apply; held = publishes skipped (stock
     * refused one, or a shot was on). */
    unsigned int publishes, held;
};
extern struct tone_curve_xpp tone_curve;
struct xpp_menu_item;
extern const struct xpp_menu_item tone_curve_item;
int tone_curve_read(unsigned int item);
int tone_curve_locked(unsigned int item);
int tone_curve_flush(unsigned int unused, unsigned int unused2);
int tone_curve_key(unsigned int code, unsigned int operation, unsigned int phase);

/* Half steps (the tone-steps mod, weak: null without it). Values in half units; axis 0 HIGHLIGHT, 1 SHADOW.
 * With it, every value of this mod (value, initial, published, shown) is in half units and a step is 0.5. */
int tone_steps_xpp_current(unsigned int axis, unsigned int key) __attribute__((weak));
int tone_steps_xpp_select(unsigned int axis, int half) __attribute__((weak));
/* XPP_TONE_CURVE_HALF_KEYS (X-S10 3.11, target define): stock has one combined TONE CURVE row whose two axes
 * keep half steps themselves. Each setting's table has 13 rows, +4 .. -2 in steps of 0.5 (setp_conv_tables
 * [0x471] / [0x473] column 3 in tenths, 40 .. -20 by 5), and the key setp_effective_get returns and
 * setp_apply_row takes is the row index (conv_lookup "from" / "to" 0), so key = 8 - value in half units:
 * every value is in half units without tone-steps. */
#ifdef XPP_TONE_CURVE_HALF_KEYS
#define TONE_CURVE_UNIT 2
#else
#define TONE_CURVE_UNIT (tone_steps_xpp_current && tone_steps_xpp_select ? 2 : 1)
#endif
int tone_curve_half_of_key(unsigned int key);       /* half-step keys 0..12 = +4 .. -2; others read as 0 */
unsigned int tone_curve_key_of_half(int half);      /* clamped to -2..+4 */

int tone_curve_value_of_key(unsigned int key);      /* a key outside 0..6 reads as 0 */
int tone_curve_key_of_value(int value);
/* One step: never past XPP_TONE_CURVE_MIN/MAX in the step's direction (a value already beyond the
 * switch range stays); always inside the stock range. */
int tone_curve_step(int value, int delta);
int tone_curve_step_units(int value, int delta, int unit);     /* the same in units of 1/unit step */
/* "H+1 S-1" and "HIGHLIGHT <+1>" / "SHADOW -1" (no arrows when locked); out holds 16 bytes. */
void tone_curve_summary_text(char *out, int highlight, int shadow);
void tone_curve_popup_text(char *out, unsigned int item, int value, int locked);
void tone_curve_summary_text_units(char *out, int highlight, int shadow, int unit);   /* "H+1.5 S-0.5" */
void tone_curve_popup_text_units(char *out, unsigned int item, int value, int locked, int unit);

/* The full screen's geometry (XPP_TONE_CURVE_SCREEN), the X70's 640x480 layout scaled to the
 * canvas: each item takes half the width, its name at the top and its scale running the height
 * (XPP_TONE_CURVE_MAX at the top, XPP_TONE_CURVE_MIN at the bottom, one tick per step), its value beside the scale at a fixed
 * height, the title low between the scales. The X100F's bottom information bar (y 436..460 on the
 * 720x480 canvas) is drawn over the screen's objects, so the title sits above it, and above the
 * MF distance scale (y 398..416): X70 y 436 showed the F number through the title (emulator, tonecurve-x70-emu). */
#define TONE_CURVE_NAME_Y 40
#define TONE_CURVE_VALUE_Y 245
#define TONE_CURVE_SCALE_TOP 110
#define TONE_CURVE_SCALE_BOTTOM 418
#define TONE_CURVE_TITLE_Y 354
int tone_curve_scale_x(int canvas_width, int x70_x);     /* 640-wide X70 x -> canvas x */
int tone_curve_scale_y(int canvas_height, int x70_y);    /* 480-high X70 y -> canvas y */
int tone_curve_column_centre(unsigned int item);         /* X70 x: 160 / 480 */
int tone_curve_tick_y(int value);
int tone_curve_tick_y_units(int value, int unit);                        /* X70 y of a value's tick (clamped to the scale) */
/* "+1", "0", "-2"; out holds 4 bytes. */
void tone_curve_value_text(char *out, int value);
void tone_curve_value_text_units(char *out, int value, int unit);   /* "+1.5": 5 bytes */

#endif
