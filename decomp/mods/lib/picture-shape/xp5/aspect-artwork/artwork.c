#include "fm_aspect_artwork.h"
#include "shape_aspect_ratio_xp5_artwork.generated.h"

static const struct FM_AspectArtwork surfaces[FM_ASPECT_ARTWORK_SURFACES] = {
    [FM_ASPECT_ARTWORK_FN] = {SHAPE_XP5_ARTWORK_FN_WIDTH, SHAPE_XP5_ARTWORK_FN_HEIGHT,
                              SHAPE_XP5_ARTWORK_FN_COUNT, shape_xp5_artwork_fn},
    [FM_ASPECT_ARTWORK_POPUP] = {SHAPE_XP5_ARTWORK_POPUP_WIDTH, SHAPE_XP5_ARTWORK_POPUP_HEIGHT,
                                 SHAPE_XP5_ARTWORK_POPUP_COUNT, shape_xp5_artwork_popup},
    [FM_ASPECT_ARTWORK_TILE] = {SHAPE_XP5_ARTWORK_TILE_WIDTH, SHAPE_XP5_ARTWORK_TILE_HEIGHT,
                                SHAPE_XP5_ARTWORK_TILE_COUNT, shape_xp5_artwork_tile},
    [FM_ASPECT_ARTWORK_VALUE] = {SHAPE_XP5_ARTWORK_VALUE_WIDTH, SHAPE_XP5_ARTWORK_VALUE_HEIGHT,
                                 SHAPE_XP5_ARTWORK_VALUE_COUNT, shape_xp5_artwork_value},
};

const struct FM_AspectArtwork *FM_AspectArtwork_surface(enum FM_AspectArtworkSurface surface)
{
    return surface < FM_ASPECT_ARTWORK_SURFACES ? &surfaces[surface] : 0;
}
