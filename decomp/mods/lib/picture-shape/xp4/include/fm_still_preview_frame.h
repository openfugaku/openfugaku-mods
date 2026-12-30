/* The preview frame the X-Processor 4 encodes with a still, and the rows of its letterboxed 3:2 picture.
 * The defaults are the X-T3 5.11's; a body whose frame differs sets them in its target facts. */
#ifndef FM_STILL_PREVIEW_FRAME_H
#define FM_STILL_PREVIEW_FRAME_H

#ifndef XP4_STILL_PREVIEW_WIDTH
#define XP4_STILL_PREVIEW_WIDTH 320
#define XP4_STILL_PREVIEW_HEIGHT 240
/* The rows the still crop takes, a multiple of 8 (still-crop/crop.c). */
#define XP4_STILL_PREVIEW_TOP 15
#define XP4_STILL_PREVIEW_PICTURE 208
#endif

#endif
