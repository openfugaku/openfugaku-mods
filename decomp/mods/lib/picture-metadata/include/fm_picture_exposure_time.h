#ifndef FM_PICTURE_EXPOSURE_TIME_H
#define FM_PICTURE_EXPOSURE_TIME_H

/* The exposure time a picture's Exif gives, in milliseconds, with its Tv in
 * centi-EV, in place of the one its last frame had. 0 ms leaves the camera's. */
void FM_PictureMetadata_exposureTime(unsigned int milliseconds, int tv);

#endif
