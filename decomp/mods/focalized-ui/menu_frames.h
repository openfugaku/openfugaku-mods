#ifndef FOCALIZED_MENU_FRAMES_H
#define FOCALIZED_MENU_FRAMES_H

/* A frame screen's body: which frame screen a row opens, and the playback
 * calls it makes on stock. The menu only presents the screen. */

#include "fm_menu.h"

struct Focalized_Frames;
struct Focalized_PlaybackFrames;

/* The frame screen row "row" opens; 0 when it opens none. */
int Focalized_menuFrames(FM_MenuId row, const struct Focalized_Frames **frames);
/* The playback stock shows: its shown frame, frame count and protection. */
int Focalized_menuFramesRead(struct Focalized_PlaybackFrames *out);
/* Step stock's playback from frame "shown" toward frame "index". */
void Focalized_menuFramesMove(unsigned int index, unsigned int shown, unsigned int count);
/* Protect, unprotect or erase the frame the screen acts on. */
void Focalized_menuFramesMark(const struct Focalized_Frames *frames, int marked);
/* Deliver the playback's dispatch while a frame operation is in flight. */
int Focalized_menuFramesProgress(void);

#endif
