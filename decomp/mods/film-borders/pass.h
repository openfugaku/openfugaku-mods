#ifndef FM_FILM_BORDERS_PASS_H
#define FM_FILM_BORDERS_PASS_H

#include "fm_still_border.h"
#include "fm_film_border.h"

/* What the pass does to a picture. */
typedef struct {
    int style;              /* enum FM_Border_style, or -1 for no frame */
    unsigned int frame;     /* the frame number on the roll */
    bool negative;          /* invert to a C-41 negative first */
    bool advance;           /* the roll moves on */
    const char *film;       /* named in the edge print */
    const char *recipe;     /* after the film, NULL for none */
} FM_BorderLook;

extern const FM_StillPass FM_BorderPass;

/* A picture reached the feature's latch: the last frame's insets no longer
 * hold. */
void FM_BorderStartPicture(void);

/* DATE STAMP stands inside the frame: its left, right and bottom widths on
 * the picture that the passes run over now. 0 for no frame, 2 for one that
 * prints over the picture. */
int film_borders_insets(unsigned int insets[3]);

/* The next frame of the roll, 1..FM_BORDER_FRAMES (0 before the first). */
#define FM_BORDER_FRAMES 36u
extern volatile int borders_frame;

/* The last picture, for tests and DATE STAMP: status 0 inverted, 1 not asked
 * for, 5 plane refused, 6 already inverted by an earlier encode, 7 no memory
 * for the tables. */
extern volatile unsigned int negative_last_status;
/* 0 drawn, 2 too small for a frame, 4 no memory for the edge print, 6 already
 * framed. */
extern volatile unsigned int borders_last_status;

#endif
