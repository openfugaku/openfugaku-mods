/* lib/osd-raster on the X-Processor Pro 2.11 (README.md, "X-Processor Pro"). The X70 adapter
 * fills stock's text raster workspace inside the synchronous upload of a kind-1 object; the
 * X-T20 twins of that hook and workspace are not resolved. Here each descriptor is decoded
 * once, on its first use, into a static arena, and the decoded pixels are queued as a kind-2
 * image through lib/osd-image. Descriptors and their data are immutable (x70_osd_raster.h), so
 * a decoded image stays valid for every later pass. Render pass only: the arena and the table
 * are touched by the UILIB draw pass alone. */
#include "x70mod.h"
#include "x70_osd_raster.h"

#define ARENA_WORDS (0xc000u / 4)       /* 48 KiB: FujiMod's brand and 46 glyphs need ~41 KiB */
#define DECODED_MAX 64

struct raster_entry {
    const struct x70_osd_raster *raster;
    unsigned int width, height, offset;
};

/* Named for tests (tests/test_raster_graph.py); render pass only. */
#if defined(FM_XT20_BULK_REGION)
unsigned int x70_osd_raster_arena[ARENA_WORDS] X70_DATA_REGION_BULK(x70_osd_raster_arena);
#else
unsigned int x70_osd_raster_arena[ARENA_WORDS];
#endif
struct raster_entry x70_osd_raster_decoded[DECODED_MAX];
unsigned int x70_osd_raster_decoded_count, x70_osd_raster_arena_used;

static const unsigned int *pixels_for(const struct x70_osd_raster *raster, unsigned int width,
                                      unsigned int height)
{
    unsigned int i, words = width * height;
    struct raster_entry *entry;

    for (i = 0; i < x70_osd_raster_decoded_count; i++) {
        entry = &x70_osd_raster_decoded[i];
        if (entry->raster == raster && entry->width == width && entry->height == height)
            return x70_osd_raster_arena + entry->offset;
    }
    if (x70_osd_raster_decoded_count == DECODED_MAX || words > ARENA_WORDS - x70_osd_raster_arena_used)
        return 0;
    entry = &x70_osd_raster_decoded[x70_osd_raster_decoded_count];
    entry->raster = raster;
    entry->width = width;
    entry->height = height;
    entry->offset = x70_osd_raster_arena_used;
    raster->draw(x70_osd_raster_arena + x70_osd_raster_arena_used, width, height, raster->data);
    x70_osd_raster_arena_used += words;
    x70_osd_raster_decoded_count++;
    return x70_osd_raster_arena + entry->offset;
}

int x70_osd_raster_in_group(unsigned int group, int x, int y, const struct x70_osd_raster *raster,
                            unsigned int width, unsigned int height, unsigned int drawn_width,
                            unsigned int drawn_height)
{
    const unsigned int *pixels;

    if (!raster || !raster->draw || !width || !height || width > 65535 || height > 65535 ||
        width > ARENA_WORDS / height || !drawn_width || !drawn_height ||
        drawn_width > 65535 || drawn_height > 65535 || group > 19)
        return -1;
    pixels = pixels_for(raster, width, height);
    if (!pixels)
        return 0;
    return x70_osd_image_in_group(group, x, y, pixels, width, height, width, drawn_width,
                                  drawn_height) ? 1 : 0;
}
