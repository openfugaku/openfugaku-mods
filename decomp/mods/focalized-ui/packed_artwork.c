/* Draws atlas cells of which some are packed artwork (lib/packed-artwork): the
 * drawn Fn body. Built only where fn-diagram/bodies.json names a drawing. */
#include "packed_artwork.h"

#include "fm_packed_artwork.h"
#include "x70mod.h"
#include "api.h"
#include "x70_lifetime.h"

/* The batch the draw below is on. Cells are drawn by one task, one at a time. */
static const void *current_batch;

static int prepare_batch(const struct x70_vector *entry, const void **resource,
                         const struct x70_vector_paints **paints)
{
    (void)entry;
    (void)paints;
    *resource = current_batch;
    return 0;
}

/* The same paths in the same order as the whole drawing, a batch at a time:
 * lib/vectors places each batch by the resource's own canvas. */
static int draw_packed(const struct x70_vector *entry, struct FM_PackedArtworkReader *reader)
{
    const unsigned int bytes = reader->packed->batch_bytes;
    void *batch = x70_calloc(bytes, 1);
    int result = 0;

    if (!batch) return -1;
    current_batch = batch;
    while (!result && FM_PackedArtwork_next(reader, batch, bytes))
        result = x70_vectors_stock_draw_with(entry, 1, entry->page, prepare_batch);
    current_batch = 0;
    x70_free(batch);
    return result;
}

int Focalized_drawVectorsWithPacked(const struct x70_vector *entries, unsigned int count,
                              unsigned int page, x70_vectors_stock_prepare_fn prepare)
{
    unsigned int i;

    for (i = 0; i < count; ++i) {
        struct FM_PackedArtworkReader reader;
        if (entries[i].page != page) continue;
        if (FM_PackedArtwork_open(&reader, ov48b_bitmap_data(entries[i].id)) ?
            draw_packed(&entries[i], &reader) :
            x70_vectors_stock_draw_with(&entries[i], 1, page, prepare)) return -1;
    }
    return 0;
}
