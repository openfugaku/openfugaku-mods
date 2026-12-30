#include "../../include/fm_jpeg_window.h"
#include "picture_shape_xp5_plane_target.generated.h"

FM_StillXP5Frame FM_StillXP5Decode(const uint8_t *params, const uint8_t *descriptor)
{
    FM_StillXP5Frame frame = {0};
    if (params) {
        frame.primary_selector = *(const uint32_t *)(params + PICTURE_SHAPE_XP5_PLANE_PRIMARY_SELECTOR_OFFSET);
        frame.secondary_selector = *(const uint32_t *)(params + PICTURE_SHAPE_XP5_PLANE_SECONDARY_SELECTOR_OFFSET);
    }
    if (descriptor) {
        frame.plane = *(const uint64_t *)(descriptor + PICTURE_SHAPE_XP5_PLANE_PLANE_ADDRESS_OFFSET);
        frame.second_plane = *(const uint64_t *)(descriptor + PICTURE_SHAPE_XP5_PLANE_SECOND_PLANE_OFFSET);
        frame.bytes = *(const uint32_t *)(descriptor + PICTURE_SHAPE_XP5_PLANE_PLANE_SIZE_OFFSET);
        frame.width_bytes = *(const uint32_t *)(descriptor + PICTURE_SHAPE_XP5_PLANE_PLANE_WIDTH_OFFSET);
        frame.height = *(const uint32_t *)(descriptor + PICTURE_SHAPE_XP5_PLANE_PLANE_HEIGHT_OFFSET);
        frame.stride = *(const uint32_t *)(descriptor + PICTURE_SHAPE_XP5_PLANE_PLANE_STRIDE_OFFSET);
        frame.flags = *(const uint32_t *)(descriptor + PICTURE_SHAPE_XP5_PLANE_PLANE_FLAGS_OFFSET);
    }
    return frame;
}
