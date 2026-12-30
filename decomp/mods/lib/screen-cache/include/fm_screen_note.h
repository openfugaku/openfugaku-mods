#ifndef FM_SCREEN_NOTE_H
#define FM_SCREEN_NOTE_H

/* A small note one mod keeps above everything stock draws, in the units of
 * stock's menu screens. Stock clears what is above its display whenever it
 * draws, so the note is presented again with every drawing; where the camera
 * can keep its pixels, the painter runs only when they change. */

/* What stock is showing under the note. */
enum FM_ScreenNoteOver {
    FM_SCREEN_NOTE_OVER_SHOOTING,   /* the shooting display, no menu open */
    FM_SCREEN_NOTE_OVER_MENU,       /* a menu, set-up screen, chooser or popup */
    FM_SCREEN_NOTE_OVER_PLAYBACK,
};

/* How long the note's kept pixels stay. There is room for one note of each:
 * WHILE_SHOWN gives its memory back once the note has left the screen. */
enum FM_ScreenNoteKeep { FM_SCREEN_NOTE_WHILE_SHOWN, FM_SCREEN_NOTE_ALWAYS };

struct FM_ScreenNote {
    enum FM_ScreenNoteKeep keep;
    int x, y;                       /* moving a note keeps its pixels */
    unsigned int width, height;
    void (*paint)(void);            /* draws the whole note with lib/osd-raster */
};

/* The note to show over what stock is drawing, or 0 for none. Called on the
 * task that draws, once per drawing. */
typedef const struct FM_ScreenNote *(*FM_ScreenNoteChooser)(enum FM_ScreenNoteOver over);

/* Start asking `choose`, once, when the screen is on (FM_BootScreenOn). */
void FM_ScreenNote_start(FM_ScreenNoteChooser choose);
/* What the chooser answers has changed: ask stock to draw again. */
void FM_ScreenNote_changed(void);
/* The same for a value chosen in stock's menu, from the action's changed
 * function: the drawing waits until its option list has closed. */
void FM_ScreenNote_chosen(void);

/* The help bar at the bottom of stock's menu screens. HINTS: stock's key
 * hints cover left..right. Otherwise the camera reports none for this
 * screen, and the end that is clear there, or that neither is. */
enum FM_ScreenHelpBar {
    FM_SCREEN_HELP_BAR_HINTS,
    FM_SCREEN_HELP_BAR_CLEAR_LEFT,
    FM_SCREEN_HELP_BAR_CLEAR_RIGHT,
    FM_SCREEN_HELP_BAR_TAKEN,
};
enum FM_ScreenHelpBar FM_ScreenNote_helpBar(int *left, int *right);

/* How notes and the other kept overlays reach the screen (the OVERLAY
 * RENDERING row): the row's value, for the mod that saves it. */
unsigned int FM_ScreenNote_rendering(void);
void FM_ScreenNote_setRendering(unsigned int rendering);

#endif
