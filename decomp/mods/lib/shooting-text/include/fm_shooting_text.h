#ifndef FM_SHOOTING_TEXT_H
#define FM_SHOOTING_TEXT_H

/* Lines over live view (README.md). Call them from a draw registered below, or from any other x70_screen_overlay draw. */

/* Tops of the lines, in 480ths of the screen's height: under stock's top row. */
enum { FM_SHOOTING_TEXT_TITLE = 56, FM_SHOOTING_TEXT_SECOND = 96, FM_SHOOTING_TEXT_THIRD = 136 };

/* Once, from startup: `draw` runs with every drawing of the screen, on the display's task. 0, or a negative error. */
int FM_ShootingText_register(void (*draw)(void));

/* The shooting display is up, without a menu over it. */
int FM_ShootingText_visible(void);

/* A centered ASCII line at `y`. */
void FM_ShootingText_line(int y, const char *text);

/* Defined where the band below is how a mod reports its work in playback; other bodies use a Focal banner. */
#if defined(A7_CARD_TARGET)
#define FM_SHOOTING_TEXT_BAND 1
#endif

/* A black band across the screen just above stock's line of shooting data: its text at the left, and along its lower edge a
 * bar that `done` of `of` fill, 0 of 0 for none. Stock draws its own bands (STORING at the top) and that line over ours. */
void FM_ShootingText_band(const char *text, unsigned int done, unsigned int of);

#endif
