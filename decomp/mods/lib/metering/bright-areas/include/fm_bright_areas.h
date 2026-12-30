/* How dark to take the background of a picture lit by flash. */
#ifndef FM_BRIGHT_AREAS_H
#define FM_BRIGHT_AREAS_H

/* Brightness is in centi-EV (100 is one stop, larger is brighter), all on one scale.
 * An exposure for a brightness puts it at middle gray; white is about 250 above. */
enum {
    FM_BRIGHT_AREAS_CELLS = 256,
    FM_BRIGHT_AREAS_BACKGROUND = 100, /* this many of the brightest cells are the background */
    FM_BRIGHT_AREAS_HIGHLIGHTS = 100, /* the harshest highlights go this far above middle gray: bright, with full color */
    FM_BRIGHT_AREAS_LEAST = 67,       /* the background is at least this much darker than metered, */
    FM_BRIGHT_AREAS_MOST = 400,       /* and at most this much: beyond it only the highlights are left */
};

/* The brightness to expose for, from the 16x16 grid of a scene before the flash.
 * It follows the harshest highlights, the six brightest cells after the first
 * two; those two are left out because the sun's disc or a bare lamp is white in
 * any picture. The background is the brighter part of the frame: people the
 * flash is for stand in front of the light, and may fill more than half of it. */
int FM_BrightAreas_expose(const short cells[FM_BRIGHT_AREAS_CELLS]);

#endif
