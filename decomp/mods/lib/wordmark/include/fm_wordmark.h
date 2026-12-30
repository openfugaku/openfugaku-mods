#ifndef FM_WORDMARK_H
#define FM_WORDMARK_H

#include "clay.h"
#include <stdint.h>

/* The FujiMod wordmark set as a word of `size` type: its lowercase at the
 * type's x-height (focal_font_metrics.h), in whole-pixel cells so every
 * stroke draws the same width. */
unsigned int FM_Wordmark_cell(unsigned int size);
/* Its box, and the rows above its baseline, at `cell`. */
unsigned int FM_Wordmark_width(unsigned int cell);
unsigned int FM_Wordmark_height(unsigned int cell);
unsigned int FM_Wordmark_baseline(unsigned int cell);

/* Declares the wordmark at `cell`, in `color`, as element `id`. */
void FM_Wordmark(Clay_ElementId id, unsigned int cell, Clay_Color color);

#endif
