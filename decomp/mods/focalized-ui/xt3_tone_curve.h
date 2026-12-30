#ifndef FOCALIZED_XT3_TONE_CURVE_H
#define FOCALIZED_XT3_TONE_CURVE_H

#include "input_profile.h"
#include <stdint.h>

/* The settings the editor reads and writes are the target's own facts (decomp/mods/targets):
 * XPP_SETP_HIGHLIGHT and XPP_SETP_SHADOW name its HIGHLIGHT and SHADOW settings (the X-T3 5.11:
 * 0x31e / 0x320 in xt3-511.h; the X-S10 3.11: 0x471 / 0x473). The same numbers are other settings on
 * other bodies (on the X-S10, 0x31e and 0x320 are Q MENU slots), so a target that names neither has
 * no editor: its TONE CURVE rows stay stock's or the tone-curve mod's. */
#if defined(XPP_SETP_HIGHLIGHT) && defined(XPP_SETP_SHADOW)
#define FOCALIZED_XT3_TONE_EDITOR 1
#define FOCALIZED_XT3_TONE_HIGHLIGHT XPP_SETP_HIGHLIGHT
#define FOCALIZED_XT3_TONE_SHADOW XPP_SETP_SHADOW
#else
#define FOCALIZED_XT3_TONE_EDITOR 0
#define FOCALIZED_XT3_TONE_HIGHLIGHT 0u
#define FOCALIZED_XT3_TONE_SHADOW 0u
#endif
/* A body whose movie menu has a TONE CURVE row of its own names that row's two settings as well
 * (XPP_SETP_HIGHLIGHT_MOVIE and XPP_SETP_SHADOW_MOVIE; the X-S10 3.11: 0x472 / 0x474, with the still
 * row's keys). The editor edits one pair at a time; a body that names no movie pair has the one. */
#if defined(XPP_SETP_HIGHLIGHT_MOVIE) && defined(XPP_SETP_SHADOW_MOVIE)
#define FOCALIZED_XT3_TONE_HIGHLIGHT_MOVIE XPP_SETP_HIGHLIGHT_MOVIE
#define FOCALIZED_XT3_TONE_SHADOW_MOVIE XPP_SETP_SHADOW_MOVIE
#else
#define FOCALIZED_XT3_TONE_HIGHLIGHT_MOVIE FOCALIZED_XT3_TONE_HIGHLIGHT
#define FOCALIZED_XT3_TONE_SHADOW_MOVIE FOCALIZED_XT3_TONE_SHADOW
#endif
/* Values are in units of FOCALIZED_XT3_TONE_UNIT steps per whole step, +4 down to -2, and stock's key is
 * the row from +4 (key = 4 * unit - value): whole steps (the X-T3, keys 0..6) or, with
 * XPP_TONE_CURVE_HALF_KEYS, half steps (the X-T4's and X-S10's combined TONE CURVE row, keys 0..12; tone-curve/xpp/
 * tone_curve_xpp.h). */
#ifdef XPP_TONE_CURVE_HALF_KEYS
#define FOCALIZED_XT3_TONE_UNIT 2
#else
#define FOCALIZED_XT3_TONE_UNIT 1
#endif

struct xpp_menu_item;

/* value and saved (what the screen opened with) hold HIGHLIGHT and SHADOW in whole steps, in half
 * steps with half keys or tone-steps; movie is 1 while the editor holds the movie menu's pair. item is the
 * lib/menu item whose row opened the editor (tone-curve's TONE CURVE row), 0 for a stock row: walkthrough
 * coverage reads it. */
struct Focalized_Xt3ToneCurveState {
    unsigned int open, selected;
    int value[2], saved[2];
    unsigned int apply_count;
    unsigned int movie;
    unsigned int item;
};
extern volatile struct Focalized_Xt3ToneCurveState Focalized_xt3ToneCurveState;

int Focalized_xt3ToneCurveActive(void);
/* Opens on the still pair, or with `movie` on the movie menu's, for the row of the lib/menu item `row` (0: stock's). */
int Focalized_xt3ToneCurveOpen(unsigned int movie, unsigned int initial_item, const struct xpp_menu_item *row);
void Focalized_xt3ToneCurveClose(int keep);
void Focalized_xt3ToneCurveMove(unsigned int item);
void Focalized_xt3ToneCurveStep(int delta);
void Focalized_xt3ToneCurveStepItem(unsigned int item, int delta);
/* The row's value text ("H 0  S 0") from the two settings of a pair; `out` holds 16 bytes. */
void Focalized_xt3ToneCurveSummary(unsigned int movie, char *out);
int Focalized_xt3ToneCurveEvent(const struct Focal_Event *event);
void Focalized_xt3ToneCurveScreen(void);

/* The editor as a page of the X100VI menu (a menu view: the node it draws whole). */
struct FM_MenuView;
void Xt3ToneCurve(const struct FM_MenuView *view);
/* Nonzero for the stock property of HIGHLIGHT TONE or SHADOW TONE, which the editor stands for: the
 * item it opens on (0 highlights, 1 shadows) in `*item`. */
int Focalized_xt3ToneCurveProperty(unsigned int property, unsigned int *item);
/* Nonzero when menu row `id` is the tone-curve mod's TONE CURVE row (the declaration tone_curve_item,
 * which lib/menu lists in place of HIGHLIGHT and SHADOW TONE): the X100VI look opens the editor on it.
 * Stock's own tone rows, where the mod is not in the build, stay the sliders they are. */
int Focalized_xt3ToneCurveRow(uint32_t id);

#endif
