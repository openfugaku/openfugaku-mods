#ifndef FM_PICTURE_ASPECT_PROVIDER_H
#define FM_PICTURE_ASPECT_PROVIDER_H

#include "../fm_picture_aspect.h"

/* Stock's still aspects by the number every ARM32 generation's INPUT block holds. */
enum FM_CameraAspect { FM_CAMERA_ASPECT_3_2 = 1, FM_CAMERA_ASPECT_16_9, FM_CAMERA_ASPECT_1_1 };

static inline bool FM_PictureAspect_equal(struct FM_PictureAspect first, unsigned int width, unsigned int height)
{
    return first.width && first.height &&
        (unsigned int)first.width * height == (unsigned int)first.height * width;
}

/* The aspect stock is set to while `aspect` is taken: its own, or 3:2 for one it lacks. */
static inline unsigned int FM_PictureAspect_native(struct FM_PictureAspect aspect)
{
    return FM_PictureAspect_equal(aspect, 16, 9) ? FM_CAMERA_ASPECT_16_9 :
        FM_PictureAspect_equal(aspect, 1, 1) ? FM_CAMERA_ASPECT_1_1 : FM_CAMERA_ASPECT_3_2;
}

static inline struct FM_PictureAspect FM_PictureAspect_ofCamera(unsigned int native)
{
    return native == FM_CAMERA_ASPECT_16_9 ? (struct FM_PictureAspect){16, 9} :
        native == FM_CAMERA_ASPECT_1_1 ? (struct FM_PictureAspect){1, 1} : (struct FM_PictureAspect){3, 2};
}

/* The camera's aspect wins: a selection made at another one waits until the camera returns to it. */
static inline struct FM_PictureAspect FM_PictureAspect_followCamera(struct FM_PictureAspect selected,
                                                                    unsigned int native)
{
    if (!native) native = FM_CAMERA_ASPECT_3_2;
    if (FM_PictureAspect_native(selected) != native ||
        (native == FM_CAMERA_ASPECT_3_2 && !FM_PictureAspect_equal(selected, 3, 2) &&
         !FM_PictureShape_cropsAspect()))
        return FM_PictureAspect_ofCamera(native);
    return selected;
}

#endif
