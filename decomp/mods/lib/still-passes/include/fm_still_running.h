#ifndef FM_STILL_RUNNING_H
#define FM_STILL_RUNNING_H
/* 1 from before the first pass of a still run until after the last one
 * returns (the generation's chain sets it): storage a pass may be using is not released
 * while it is set (lib/effect-arena). */
extern volatile unsigned int x70_still_passes_running;
#endif
