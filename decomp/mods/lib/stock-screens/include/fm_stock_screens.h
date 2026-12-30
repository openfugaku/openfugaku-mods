/* Drawing over a screen stock draws itself. */
#ifndef FM_STOCK_SCREENS_H
#define FM_STOCK_SCREENS_H

#include <stdint.h>

#include "fm_event.h"

/* The stock screens a body can name. */
enum FM_StockScreen {
    FM_STOCK_SCREEN_BATTERY_AGE = 1, /* SET UP, USER SETTING, BATTERY AGE */
    /* Live view with stock's readouts shown: standby, half-press, focus lock,
     * a burst, a movie being recorded. Not with the readouts switched off and not
     * the review after a shot. In a still mode also while stock has turned the
     * readouts for a camera held in portrait: see `turned`. */
    FM_STOCK_SCREEN_SHOOTING_STILL,
    FM_STOCK_SCREEN_SHOOTING_MOVIE,
};

/* Stock has drawn a named screen and has not shown it yet. Positions below are
 * in units of width by height: stock's own layout units for a menu page, the
 * display's pixels for a shooting screen (900 by 600 on the rear screen, 1600
 * by 1200 in the viewfinder). On stock's display task. Nothing is emitted for a
 * screen without a name here. */
struct FM_StockScreenDrawn {
    enum FM_StockScreen screen;
    int width, height;
    /* 1 when stock has turned its readouts for a camera held in portrait, still
     * modes only. The display and its positions stay as they are: draw with the
     * _turned calls, or the text lies on its side. */
    int turned;
};
FM_EVENT(FM_StockScreenDrawn, FM_EVENT_TASK, "none", 0, 0);

/* Only inside a FM_StockScreenDrawn handler. Later calls draw over earlier
 * ones. rgb is 0xRRGGBB. The text is ASCII and is copied; a character advances
 * cellWidth / 2 + 2. A box narrower than 3 units is not drawn. */
void FM_StockScreens_text(int x, int y, const char *text, int cellWidth, int cellHeight, uint32_t rgb);
void FM_StockScreens_box(int x, int y, int width, int height, uint32_t rgb);

/* The same, in the lettering of stock's own shooting readouts: narrow, with a
 * dark outline. A character advances cellWidth and is drawn to fill cellHeight;
 * the letterforms are right at 14 by 30 and its multiples. That font has the
 * digits, '-' and 'm'; it lacks most other letters and the brackets. */
void FM_StockScreens_label(int x, int y, const char *text, int cellWidth, int cellHeight, uint32_t rgb);

/* The same two for a turned screen: the text runs up the display and its top faces
 * left, as stock's own readouts do in both portrait positions. x is the edge the
 * text's top faces, y the lower end, where the text starts. */
void FM_StockScreens_textTurned(int x, int y, const char *text, int cellWidth, int cellHeight, uint32_t rgb);
void FM_StockScreens_labelTurned(int x, int y, const char *text, int cellWidth, int cellHeight, uint32_t rgb);

/* 1 while a still mode stands by with its readouts shown and nothing over them: no
 * menu, no button held, no review, no interval run. 0 for a camera held in portrait.
 * From any task. */
int FM_StockScreens_stillStandby(void);

/* Ask stock to draw the shooting screen again, for a value of the caller's that
 * changed while stock had nothing new to draw. Does nothing while another
 * screen or a menu is up. The answer is another FM_StockScreenDrawn, so ask only
 * when the value differs from the one drawn last. From any task; never from an
 * interrupt or a timer callback. */
void FM_StockScreens_redrawShooting(void);

#endif
