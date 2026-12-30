/* The distance the lens is focused at, with the optics it was read with, for
 * a part that shows it on the shooting display (zone-focus).
 *
 * Provisional: only bodies whose lens position converts to a distance answer,
 * which today are the X70 (exr2/preset) and X-Processor Pro
 * (xpp/preset). A body that wires neither cannot link a user of this header. One user per image. */
#ifndef FM_FOCUS_DISTANCE_H
#define FM_FOCUS_DISTANCE_H

#define FM_FOCUS_DISTANCE_INFINITE 0u

struct FM_FocusDistance {
    unsigned int distance_mm;       /* or FM_FOCUS_DISTANCE_INFINITE */
    unsigned int focal_tenths;      /* the lens's own focal length, 0.1 mm */
    unsigned int f_number_100;      /* the F-number the display shows, x100 */
    int position;                   /* in the lens's own units */
};

/* Follow the focus while wanted() answers 1. Call once while starting.
 *
 * draw() runs on the display task at the end of every drawing of stock's
 * display. changed() runs on a task that may use the heap: a reading other
 * than the one drawn last is there, or the following began. It answers 1
 * when it is ready for draw(), or 0 to be asked again. ended() runs there
 * too, after wanted() stopped answering 1. wanted() may be asked on any task;
 * the following begins with the next drawing. */
void FM_FocusDistance_start(void (*draw)(void), int (*wanted)(void), int (*changed)(void), void (*ended)(void));

/* From draw() only. 1 and the reading while it still describes the lens. 0
 * with reading untouched while there is none or wanted() answers 0. */
int FM_FocusDistance_read(struct FM_FocusDistance *reading);

/* What draw() makes of a reading changed, such as by a choice of the user.
 * Where stock does not draw by itself, this has it draw again. */
void FM_FocusDistance_drawAgain(void);

/* Shooting with nothing pressed, in manual focus, or in any focus mode with
 * autofocus set. Any task; asks nothing of stock's display. */
int FM_FocusDistance_shooting(int autofocus);
/* From draw() only: stock's shooting symbols are on the display. */
int FM_FocusDistance_symbolsShown(void);

/* A digital crop enlarges the picture *after / *before times. Equal numbers:
 * no crop. */
void FM_FocusDistance_enlargement(unsigned int *before, unsigned int *after);

/* From draw() only: how to draw on the display of this drawing, and the place
 * of a block above stock's MF distance scale. 0: not now. */
struct FM_FocusDistanceView {
    void (*image)(void *context, int x, int y, const void *pixels,
                  unsigned int width, unsigned int height, unsigned int stride);
    void *context;
    int center_x, top;
};
int FM_FocusDistance_view(struct FM_FocusDistanceView *view);

#endif
