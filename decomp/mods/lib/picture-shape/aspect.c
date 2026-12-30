#include "fm_picture_aspect.h"
#include "fm_capture_geometry.h"

struct FM_PictureAspect FM_PictureShape_aspect(void)
{
    struct FM_CaptureFormatsGeometry selected = FM_CaptureFormats_geometry();
    struct FM_PictureAspect aspect = {selected.aspect_width, selected.aspect_height};
    if (!aspect.width || !aspect.height) aspect = (struct FM_PictureAspect){3, 2};
    return FM_PictureShape_effectiveAspect(aspect);
}
