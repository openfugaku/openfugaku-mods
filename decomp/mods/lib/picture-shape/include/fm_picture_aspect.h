#ifndef FM_PICTURE_ASPECT_H
#define FM_PICTURE_ASPECT_H

#include <stdbool.h>
#include <stdint.h>

struct FM_PictureAspect {
    uint16_t width, height;
};

/* The proportion the next still is saved in when a feature selected `selected`. The camera's
 * own aspect stands while it, or the shooting mode, does not let the picture be cropped. */
struct FM_PictureAspect FM_PictureShape_effectiveAspect(struct FM_PictureAspect selected);

/* The same for what the features select now (FM_CaptureFormatsQuery); 3:2 without a selection. */
struct FM_PictureAspect FM_PictureShape_aspect(void);

/* Whether a still in the present shooting mode can be cropped to a proportion stock lacks. */
bool FM_PictureShape_cropsAspect(void);

/* False while the camera shows a movie's menu, which has no still shape to set. Always true where
 * stills and movies share one menu. */
bool FM_PictureShape_inStillMenu(void);

/* Stock's own pixel dimensions of an IMAGE SIZE (0 L, 1 M, 2 S) at one of its aspects; false
 * for another proportion or where the table is not located. */
bool FM_PictureShape_stockDimensions(unsigned int size, struct FM_PictureAspect aspect,
                                     unsigned int *width, unsigned int *height);

#endif
