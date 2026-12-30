#ifndef FM_CROP_JPEG_H
#define FM_CROP_JPEG_H
#include "fm_capture_crop.h"
/* Write a centered capture crop in the JPEG MakerNote's coordinate system.
 * CropFlag describes whether the containing file is RAW or rendered JPEG;
 * image pixels remain unchanged.
 * digital_zoom selects CropMode=8; aspect-only crops use CropMode=0. */
int FM_capture_crop_write_jpeg(unsigned char *jpeg, unsigned int size,
                              const struct FM_crop_rectangle *crop, int digital_zoom, int raw);
/* Accept the explicit span returned by the stock EXIF header writer. */
int FM_capture_crop_write_exif_header(unsigned char *header, unsigned int size,
                                     const struct FM_crop_rectangle *crop, int digital_zoom, int raw);
/* Update both LONG/count-one EXIF dimensions after validating both rows. A pair of
 * zero expected values accepts any original dimensions at 1.00x. Zoom in
 * hundredths applies only to an existing SHORT/count-one 35 mm equivalent.
 * A zoomed output requires matching stock dimensions and a smaller width. */
int FM_capture_crop_set_exif_output(unsigned char *header, unsigned int size,
                                        unsigned int width, unsigned int height,
                                        unsigned int expected_width, unsigned int expected_height,
                                        unsigned int zoom);
/* Multiply an existing SHORT/count-one FocalLengthIn35mmFilm by a crop
 * factor in hundredths, keeping the optical FocalLength. For a crop taken
 * from pixels stock did not already teleconvert. */
int FM_capture_crop_scale_exif_focal(unsigned char *header, unsigned int size, unsigned int zoom);
#endif
