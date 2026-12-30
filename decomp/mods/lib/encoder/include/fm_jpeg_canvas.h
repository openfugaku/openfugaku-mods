#ifndef FM_JPEG_CANVAS_H
#define FM_JPEG_CANVAS_H

/* Capture publishes a successful composition. Playback needs its dimensions
 * even after the encoder has released the pixels. */
void FM_StillJpeg_noteCanvas(unsigned int width, unsigned int height);
int FM_StillJpeg_matchesCanvas(unsigned int width, unsigned int height);

#endif
