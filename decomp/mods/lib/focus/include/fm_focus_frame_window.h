#ifndef FM_FOCUS_FRAME_WINDOW_H
#define FM_FOCUS_FRAME_WINDOW_H

/* Keeping the autofocus point inside the picture a crop leaves (FM_PictureShape_aspect).
 * A feature that changed the crop calls this on the UI task: a point now outside the picture
 * moves back in and is saved as stock saves a moved one. On a body whose part leaves the
 * point to stock, it does nothing. */
void FM_Focus_keepPointInFrame(void);

#endif
