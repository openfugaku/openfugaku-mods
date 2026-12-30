#ifndef FM_CROP_ENLARGEMENT_H
#define FM_CROP_ENLARGEMENT_H

#include <stdbool.h>

/* Whether a still cropped by stock's digital teleconverter is enlarged to the selected IMAGE
 * SIZE, as stock does. One owner, asked for each still; false saves the crop at its own size. */
void FM_PictureShape_setCropEnlarged(bool (*enlarged)(void));

#endif
