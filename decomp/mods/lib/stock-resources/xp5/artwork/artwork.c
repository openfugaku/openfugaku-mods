#include "fm_uilib_artwork.h"
#include "fm_block_write.h"
#include "stock_resources_xp5_artwork_target.generated.h"

#define ARTWORK_FIELD(field) STOCK_RESOURCES_XP5_ARTWORK_UILIB_ARTWORK_ ## field

enum { STOCK_PREFIX = 0xff000000u };

static volatile struct FM_UilibArtwork *row_of(unsigned int id)
{
    unsigned int row = id - STOCK_PREFIX;
    if (id < STOCK_PREFIX || row >= ARTWORK_FIELD(ROWS))
        return 0;
    return (volatile struct FM_UilibArtwork *)(uintptr_t)ARTWORK_FIELD(CATALOG) + row;
}

int FM_UilibArtwork_stock(unsigned int id, struct FM_UilibArtwork *out)
{
    volatile struct FM_UilibArtwork *row = row_of(id);
    if (!row)
        return 0;
    out->width = row->width;
    out->height = row->height;
    out->kind = row->kind;
    out->data = row->data;
    return 1;
}

int FM_UilibArtwork_replace(unsigned int id, const struct FM_UilibArtwork *picture)
{
    volatile struct FM_UilibArtwork *row = row_of(id);
    struct fm_block_entry entry, group[FM_BLOCK_GROUP];
    unsigned int members = 0;
    if (!row)
        return 0;
    if (!fm_block_writable((uintptr_t)row, sizeof *row)) {
        if (fm_block_write_find((uintptr_t)row, &entry))
            return 0;
        members = fm_block_group(&entry, group);
        if (fm_block_write_open(group, members))
            return 0;
    }
    row->width = picture->width;
    row->height = picture->height;
    row->kind = picture->kind;
    row->data = picture->data;
    if (members)
        fm_block_write_close(group, members);
    return 1;
}
