#ifndef FM_EXPOSURE_FRAME_H
#define FM_EXPOSURE_FRAME_H

/* The share, in 1/256, of [start, end) that lies inside [left, right). */
unsigned int FM_exposure_frame_share(unsigned int start, unsigned int end,
                                     unsigned int left, unsigned int right);

#endif
