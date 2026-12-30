#include "focal_runtime_pictures_icons.h"

#include <string.h>
#include "focal_assets.h"
#include "x70_icon_raster.h"
#include "x70_icons.h"
#include "x70_vectors.h"

enum {
    PAGE = X70_VECTORS_NATIVE_PAGE,
    CELL = FOCAL_RUNTIME_PICTURES_ICONS_HEIGHT + 2,
};

struct Focal_RuntimePicturesIconsState Focal_RuntimePicturesIcons_state;

static struct x70_vectors cache;
static const struct x70_vector_atlases atlases = {{&cache, 0}};
static struct x70_icon_raster raster;
/* One cell with its transparent border, as the rasterizer writes it. */
static unsigned char cell[CELL * CELL];
static unsigned char page[PAGE * PAGE];
static int ready;
/* Counts the changes of the page's bytes; never 0. */
static unsigned int page_generation = 1;

static const struct x70_icon_definition *find_icon(unsigned int id)
{
    unsigned int index;
    for (index = 0; index < x70_icon_definition_count; ++index)
        if (x70_icon_definitions[index].id == id)
            return &x70_icon_definitions[index];
    return 0;
}

/* Turn the square cell of `size` pixels in place by quarter turns; its
 * border turns with the ink. */
static void turn(unsigned int size, unsigned int turns)
{
    unsigned int x, y;
    for (; turns; --turns) {
        /* A quarter turn clockwise: transpose, then mirror each row. */
        for (y = 0; y < size; ++y)
            for (x = y + 1u; x < size; ++x) {
                const unsigned char swap = cell[y * size + x];
                cell[y * size + x] = cell[x * size + y];
                cell[x * size + y] = swap;
            }
        for (y = 0; y < size; ++y)
            for (x = 0; x < size / 2u; ++x) {
                const unsigned char swap = cell[y * size + x];
                cell[y * size + x] = cell[y * size + size - 1u - x];
                cell[y * size + size - 1u - x] = swap;
            }
    }
}

/* A cell for owned icon `id` at `height`: placed on the page's shelf,
 * rasterized, and entered in the table only when both succeeded. */
static void add(unsigned int id, unsigned int height)
{
    struct Focal_RuntimePicturesIconsState *state = &Focal_RuntimePicturesIcons_state;
    const unsigned int outline_source = x70_icons_outline_source(id);
    const unsigned int outline = outline_source ? x70_icons_outline_width(id) : 0;
    const unsigned int turned = outline_source ? outline_source : id;
    const unsigned int turns = x70_icons_turns(turned);
    const struct x70_icon_definition *icon = find_icon(x70_icons_turn_source(turned));
    const unsigned int size = height + 2u;
    unsigned int x = cache.shelf_x, y = cache.shelf_y, shelf = cache.shelf_height, row;
    struct x70_vector *entry;
    if (!icon) {
        /* A blurred silhouette (of any source), or an id of stock's. */
        if (x70_vectors_shadow_source(id))
            ++state->shadows;
        else
            ++state->foreign;
        return;
    }
    if (!height || height > FOCAL_RUNTIME_PICTURES_ICONS_HEIGHT) {
        ++state->refused;
        return;
    }
    if (x + size > PAGE) {
        x = 0;
        y += shelf;
        shelf = 0;
    }
    if (cache.count == X70_VECTORS_MAX || y + size > PAGE) {
        ++state->full;
        return;
    }
    memset(cell, 0, size * size);
    if (x70_icon_rasterize(&raster, icon, height, height, outline, cell)) {
        ++state->refused;
        return;
    }
    turn(size, turns);
    for (row = 0; row < size; ++row)
        memcpy(page + (y + row) * PAGE + x, cell + row * size, size);
    if (!++page_generation) page_generation = 1;
    entry = &cache.entries[cache.count];
    *entry = (struct x70_vector){
        .id = id, .height = (unsigned short)height, .width = 0, .page = 0,
        .x = (unsigned short)(x + 1u), .y = (unsigned short)(y + 1u),
        .w = (unsigned short)height, .h = (unsigned short)height,
    };
    cache.shelf_x = x + size;
    cache.shelf_y = y;
    cache.shelf_height = shelf > size ? shelf : size;
    /* The entry is whole before the count names it. */
    __sync_synchronize();
    ++cache.count;
    ++state->cells;
    state->rows = cache.shelf_y + cache.shelf_height;
}

static const struct x70_vector_atlases *prepare(const struct Focal_VectorAsset *assets,
                                                unsigned int count)
{
    unsigned int index;
    if (!ready) {
        x70_vectors_init(&cache, PAGE, X70_VECTORS_ALPHA8);
        ready = 1;
    }
    for (index = 0; index < count; ++index)
        if (!assets[index].paint_set &&
            !x70_vectors_find(&cache, assets[index].id, assets[index].size))
            add(assets[index].id, assets[index].size);
    return &atlases;
}

/* A presenter's texture of the page. */
static void textured(const struct x70_vectors *which, unsigned int number, unsigned int name)
{
    if (which == &cache && number < X70_VECTORS_PAGES)
        cache.textures[number] = name;
}

static const unsigned char *pixels(const struct x70_vectors *which, unsigned int number)
{
    return which == &cache && !number ? page : 0;
}

static unsigned int generation(const struct x70_vectors *which, unsigned int number)
{
    return which == &cache && !number ? page_generation : 0;
}

const struct Focal_RuntimePicturesArtwork Focal_RuntimePicturesIcons_artwork = {
    .prepare = prepare,
    .pixels = pixels,
    .textured = textured,
    .generation = generation,
};
