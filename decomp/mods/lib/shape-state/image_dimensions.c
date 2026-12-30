#include "fm_aspect_catalog.h"
#include "fm_picture_aspect.h"

int image_size_dimensions(int size, image_aspect_ratio_t aspect_ratio,
                          unsigned int *width, unsigned int *height)
{
    static const unsigned short widths[] = {4896,3456,2496};
    static const unsigned short heights[] = {3264,2304,1664};
    struct image_aspect_bounds bounds;
    if (!width || !height || size<0 || size>2 || !image_aspect_ratio_valid(aspect_ratio)) return 0;
    if (FM_PictureShape_stockDimensions((unsigned int)size,
            (struct FM_PictureAspect){aspect_ratio.width, aspect_ratio.height}, width, height)) return 1;
    if (!image_aspect_bounds_for(aspect_ratio,widths[size],heights[size],16,8,&bounds)) return 0;
    *width=bounds.width; *height=bounds.height;
    return 1;
}
