#ifndef FOCUS_BKT_MOVE_H
#define FOCUS_BKT_MOVE_H

/* Where the lens stands for each frame of a series. Positions are in the
 * lens's own units, which fall toward infinity on the XF lenses measured. */

/* The least a lens is asked to move: an XF23mmF1.4 R stayed where it was for
 * 5 units and moved for 10. No plan has frames
 * closer than this. */
#define FOCUS_BKT_MOVE_MIN 10

/* `frames` lens positions, evenly spaced from `first` to `last`. */
struct FocusBkt_Plan { int first, last, frames; };

/* A series from the lens's `position` to `last`, both included: as few frames
 * as `spacing` units between them allow, at most `most`. One frame when `last`
 * is closer than a lens can be asked to move. */
struct FocusBkt_Plan FocusBkt_planTo(int position, int last, int spacing, int most);

/* MANUAL: `frames` frames of STEP `step` toward infinity. The series ends at
 * infinity when that comes first, its frames spread evenly up to it. */
struct FocusBkt_Plan FocusBkt_planManual(int position, int infinity, int step, int frames);

/* AUTO: the frames from the lens's position to START, spaced by `depth`, the
 * depth of field, at most `most`. */
struct FocusBkt_Plan FocusBkt_planAuto(int position, int start, int depth, int most);

/* Depth of field in lens units when the lens gives the body no scale:
 * 32 units per F-number, measured on the XF16mmF1.4 R WR (kits 105, 105b). */
int FocusBkt_fallbackDepth(unsigned int n100);

/* The STEP of the menu's scale nearest a plan's spacing. */
int FocusBkt_stepOf(const struct FocusBkt_Plan *plan);

/* The change that takes the lens from `position` to the frame after `taken`,
 * 1 to frames - 1. A lens lands a few units off its last target; its next move
 * makes up for that, but is never less than FOCUS_BKT_MOVE_MIN. */
int FocusBkt_move(const struct FocusBkt_Plan *plan, int taken, int position);

#endif
