/* TONE CURVE values and screen geometry (values.c has no firmware calls, so
 * tests/test_values.py compiles it on the host). */
#ifndef TONE_CURVE_H
#define TONE_CURVE_H

#define TONE_CURVE_ITEMS 2   /* 0 HIGHLIGHTS, 1 SHADOWS */
#define TONE_CURVE_MIN (-4) /* signed half units */
#define TONE_CURVE_STOCK_MAX 4   /* +2: the stock records */
#define TONE_CURVE_MAX 8         /* +4, with tone-steps */

/* Stock row availability (ui_setting_availability). */
#define TONE_CURVE_AVAILABLE 0
#define TONE_CURVE_LOCKED 2
#define TONE_CURVE_HIDDEN 3

/* Overlay coordinates, 640x480: each item takes half the screen, its name
 * at the top (below the build stamp) and its scale running the height. */
#define TONE_CURVE_NAME_Y 40
#define TONE_CURVE_VALUE_Y 245   /* text top: the scale's middle */
#define TONE_CURVE_SCALE_TOP 110
#define TONE_CURVE_SCALE_BOTTOM 418
#define TONE_CURVE_TITLE_Y 436   /* screen title, bottom centre between the scales */

/* published: the values live view was last given. applies counts stock
 * ui_apply_setting calls (OK only), previews input-setting writes,
 * publishes settings publications; overlaps counts
 * publications made with the stock hold set (always 0), held_keys keys read
 * while it was set, busy_keys keys read while a publication was queued,
 * outstanding or held, deferred OK/BACK presses held back while busy, refused
 * publication requests the UI-task executor refused. status: stock's
 * availability for each row, last asked; locked: items not available when
 * the screen opened (not selectable or changeable). */
struct tone_curve_state {
    int open, selected;
    int value[TONE_CURVE_ITEMS];
    int initial[TONE_CURVE_ITEMS];
    int published[TONE_CURVE_ITEMS];
    int pending;                   /* OK/BACK held back while busy */
    int draws, keys, applies, previews, publishes, oks, cancels;
    int overlaps, held_keys, busy_keys, deferred, refused;
    int status[TONE_CURVE_ITEMS];  /* stock availability, last asked */
    int locked[TONE_CURVE_ITEMS];  /* items stock locks, while the screen is open */
};

struct tone_curve_scale { int x, top, bottom, max; };

/* The screen, its callbacks and its UI-task publication batch, global so
 * tests/test_screen.py can mount and call them. */
struct x70_menu_item;
extern const struct x70_menu_item tone_curve_screen;
int tone_curve_activate(const struct x70_menu_item *item, int event);
int tone_curve_input(const struct x70_menu_item *item, unsigned int key, unsigned int phase);
int tone_curve_flush(unsigned int unused, unsigned int unused2);
int tone_curve_row_visible(const struct x70_menu_item *item);
int tone_curve_row_disabled(const struct x70_menu_item *item);
int tone_curve_shadow_visible(const struct x70_menu_item *item);
int tone_curve_shadow_disabled(const struct x70_menu_item *item);

int tone_curve_value_from_index(int index);
int tone_curve_index_from_value(int value);
/* value + delta within TONE_CURVE_MIN .. max. */
int tone_curve_step(int value, int delta, int max);
/* Signed half units formatted as -2 .. +4; out holds 6 bytes. */
void tone_curve_format(char *out, int value);
/* "H+1.5 S-1.5"; out holds 16 bytes. */
void tone_curve_row_value(char *out, int highlight, int shadow);
int tone_curve_column_centre(unsigned int item);
/* A scale from TONE_CURVE_MIN at the bottom to max at the top. */
void tone_curve_scale(struct tone_curve_scale *scale, int x, int max);
int tone_curve_tick_y(const struct tone_curve_scale *scale, int value);

#endif
