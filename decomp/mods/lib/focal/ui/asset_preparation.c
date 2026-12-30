#include "focal_assets.h"
#include "x70_icons.h"

/* Each completed batch restores the stock font/vector state before the
 * caller's optional work-boundary callback. Foreground callers pass none. */
#define ASSET_BATCH_LIMIT 8u

static unsigned int vector_family(unsigned int id)
{
    unsigned int source = x70_vectors_shadow_source(id);
    id = source ? source : id;
    return x70_icons_outline_source(id) || x70_icons_turns(id) ? 0xfeu : id >> 24;
}

int Focal_prepareLayoutVectors(const struct Focal_LayoutAssets *assets,
                               struct x70_vectors *vectors,
                               const struct Focal_Artwork *artwork,
                               Focal_AssetYieldFn yield, void *yield_context)
{
    struct Focal_VectorAsset batch[ASSET_BATCH_LIMIT];
    unsigned int i, j;

    for (i = 0; i < assets->vector_count; ++i) {
        const struct Focal_VectorAsset *asset = &assets->vectors[i];
        unsigned int count = 0;
        unsigned int family = vector_family(asset->id);

        if (x70_vectors_find_painted(vectors, asset->id, asset->size, asset->width,
                                     asset->paint_set)) continue;
        for (j = i; j < assets->vector_count && count < ASSET_BATCH_LIMIT; ++j) {
            const struct Focal_VectorAsset *candidate = &assets->vectors[j];
            unsigned int k;
            if (candidate->size != asset->size ||
                vector_family(candidate->id) != family ||
                x70_vectors_find_painted(vectors, candidate->id, candidate->size,
                                         candidate->width, candidate->paint_set))
                continue;
            for (k = 0; k < count; ++k)
                if (batch[k].id == candidate->id && batch[k].width == candidate->width &&
                    batch[k].paint_set == candidate->paint_set) break;
            if (k == count) batch[count++] = *candidate;
        }
        if (!count) continue;
        if (artwork->ensure(vectors, batch, count, asset->size)) {
            unsigned int missing;
            if (!artwork->keep_failed_missing) return -1;
            /* One icon the artwork cannot prepare must not tear the whole
             * page down: keep the batch's other icons and leave a failed one
             * missing, to be retried on a later frame. */
            for (missing = 0; missing < count; ++missing)
                (void)artwork->ensure(vectors, &batch[missing], 1, asset->size);
        }
        if (yield) yield(yield_context);
    }
    return 0;
}

