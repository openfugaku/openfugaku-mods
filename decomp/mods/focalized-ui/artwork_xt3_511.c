/* The X-T3 page's artwork: FujiMod's own icons (lib/icons), rasterized on the CPU into the shared
 * vector atlas. The X-T3's stock vector resources are not read, so an id from stock's table
 * (high byte 0xff) is left out of the frame. */
#include "focal_assets.h"
#include "graphics_budget.h"
#include "x70_icons.h"
#include "x70_vectors.h"

/* Owned icons rasterize through lib/icons, in the batch the layer asks for. */
static int ensure_artwork(struct x70_vectors *vectors, const struct Focal_VectorAsset *assets,
                          unsigned int count, unsigned int height)
{
    unsigned int ids[X70_VECTORS_MAX];
    unsigned int source = count ? x70_vectors_shadow_source(assets[0].id) : 0;
    unsigned int id = source ? source : (count ? assets[0].id : 0);
    if (!vectors || (count && !assets) || count > X70_VECTORS_MAX) return -1;
    if (count && (x70_icons_outline_source(id) || id >> 24 == 0xfeu)) {
        for (unsigned int i = 0; i < count; ++i) ids[i] = assets[i].id;
        return x70_icons_ensure(vectors, ids, count, height);
    }
    return 0;
}

static int colored(unsigned int id, unsigned int paint_set)
{
    (void)id;
    (void)paint_set;
    return 0;
}

const struct Focal_Artwork Focalized_xt3Artwork = {
    .ensure = ensure_artwork,
    .colored = colored,
    .budget_bytes = FOCALIZED_ARTWORK_BUDGET_BYTES,
};
