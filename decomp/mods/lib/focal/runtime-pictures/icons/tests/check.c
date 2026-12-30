/* The icons artwork of the pictures frames provider: cells are filled once
 * per icon and height, lie apart on the page with a transparent border,
 * hold ink, and everything that is not an owned icon that fits is refused
 * and counted. */
#include "focal_runtime_pictures_icons.h"

#include <assert.h>
#include <string.h>
#include "focal_assets.h"
#include "x70_icons.h"
#include "x70_vectors.h"

static const struct Focal_RuntimePicturesArtwork *const artwork = &Focal_RuntimePicturesIcons_artwork;
static const struct Focal_RuntimePicturesIconsState *const state = &Focal_RuntimePicturesIcons_state;

/* The ink of a cell: its alpha sum, and whether a pixel of its border ring
 * (one pixel outside the cell) is not transparent. */
static unsigned int ink(const struct x70_vectors *cache, const struct x70_vector *cell, int *ring)
{
    const unsigned char *page = artwork->pixels(cache, cell->page);
    unsigned int x, y, sum = 0;
    assert(page && cell->x >= 1 && cell->y >= 1);
    *ring = 0;
    for (y = cell->y - 1u; y <= (unsigned int)cell->y + cell->h; ++y)
        for (x = cell->x - 1u; x <= (unsigned int)cell->x + cell->w; ++x) {
            const unsigned char alpha = page[y * cache->page_size + x];
            if (y < cell->y || y == (unsigned int)cell->y + cell->h || x < cell->x ||
                x == (unsigned int)cell->x + cell->w)
                *ring |= alpha != 0;
            else
                sum += alpha;
        }
    return sum;
}

/* The alpha at (column, row) of a cell. */
static unsigned char at(const struct x70_vectors *cache, const struct x70_vector *cell,
                        unsigned int column, unsigned int row)
{
    return artwork->pixels(cache, cell->page)[(cell->y + row) * cache->page_size + cell->x + column];
}

int main(void)
{
    const unsigned int right = X70_ICON_TURNED(X70_ICON_POINTER, 2u);
    const unsigned int outline = x70_icons_outline_id(X70_ICON_POINTER, 16u);
    struct Focal_VectorAsset first[] = {
        {X70_ICON_CHECK, 22, 0, 0},
        {X70_ICON_POINTER, 24, 0, 0},
        {right, 24, 0, 0},
        {outline, 24, 0, 0},
        {X70_ICON_CAMERA, 34, 0, 0},
        /* Refused: a stock vector, a blurred silhouette, a painted place,
         * an icon too tall. */
        {X70_VECTOR_ID(7), 24, 0, 0},
        {0, 40, 0, 0},
        {X70_ICON_CHECK, 30, 3, 0},
        {X70_ICON_CHECK, FOCAL_RUNTIME_PICTURES_ICONS_HEIGHT + 1, 0, 0},
    };
    const struct x70_vector_atlases *atlases;
    const struct x70_vectors *cache;
    const struct x70_vector *pointer, *turned, *wide, *check;
    unsigned int texture = 99, index, other, x, y, differ = 0, generation, cells;
    int ring;

    struct Focal_VectorAsset *shadow = &first[6];
    shadow->id = x70_vectors_shadow_id(X70_ICON_CAMERA, 4.0f);
    assert(shadow->id);
    atlases = artwork->prepare(first, sizeof first / sizeof *first);
    assert(atlases && atlases->cache[0] && !atlases->cache[1]);
    cache = atlases->cache[0];
    assert(cache->format == X70_VECTORS_ALPHA8 && cache->page_size == X70_VECTORS_NATIVE_PAGE);
    assert(state->cells == 5 && cache->count == 5);
    assert(state->foreign == 1 && state->shadows == 1 && state->refused == 1 && state->full == 0);
    assert(!x70_vector_atlases_find(atlases, shadow->id, 40, &texture));
    assert(!artwork->pixels(cache, 1) && !artwork->pixels(0, 0));

    /* Every cell is found through the batch's lookup, holds ink, and has a
     * transparent ring; no two cells with their rings overlap. */
    for (index = 0; index < 5; ++index) {
        const struct x70_vector *cell = x70_vector_atlases_find(atlases, first[index].id,
                                                                first[index].size, &texture);
        assert(cell && texture == 0 && cell->w == first[index].size && cell->h == cell->w);
        assert(ink(cache, cell, &ring) > 255u * cell->w / 2u && !ring);
        assert(cell->x + cell->w < cache->page_size && cell->y + cell->h < cache->page_size);
        for (other = 0; other < index; ++other) {
            const struct x70_vector *before = &cache->entries[other];
            assert(cell->x - 1 >= before->x + before->w + 1 || before->x - 1 >= cell->x + cell->w + 1 ||
                   cell->y - 1 >= before->y + before->h + 1 || before->y - 1 >= cell->y + cell->h + 1);
        }
    }
    assert(!x70_vector_atlases_find(atlases, X70_VECTOR_ID(7), 24, &texture));
    assert(!x70_vector_atlases_find_painted(atlases, X70_ICON_CHECK, 30, 0, 3, &texture));
    assert(state->rows > 34 && state->rows <= X70_VECTORS_NATIVE_PAGE);

    /* A half turn is the source's cell read backwards; the outline holds
     * more ink than its source; the check is not the pointer. */
    pointer = x70_vectors_find(cache, X70_ICON_POINTER, 24);
    turned = x70_vectors_find(cache, right, 24);
    wide = x70_vectors_find(cache, outline, 24);
    check = x70_vectors_find(cache, X70_ICON_CHECK, 22);
    for (y = 0; y < 24; ++y)
        for (x = 0; x < 24; ++x) {
            assert(at(cache, turned, x, y) == at(cache, pointer, 23 - x, 23 - y));
            differ += at(cache, turned, x, y) != at(cache, pointer, x, y);
        }
    assert(differ > 24);
    assert(ink(cache, wide, &ring) > ink(cache, pointer, &ring));
    assert(ink(cache, check, &ring) != ink(cache, pointer, &ring));

    /* The page's generation names its bytes: it is not 0, and the same
     * request again fills nothing and leaves it; the refusals count again. */
    generation = artwork->generation(cache, 0);
    assert(generation && !artwork->generation(cache, 1) && !artwork->generation(0, 0));
    assert(artwork->prepare(first, sizeof first / sizeof *first) == atlases);
    assert(artwork->generation(cache, 0) == generation);
    assert(state->cells == 5 && cache->count == 5 && state->foreign == 2 && state->refused == 2 &&
           state->shadows == 2);

    /* The page fills: later icons are refused and counted, the cells
     * already there stay, and the count never passes the table. */
    for (index = 1; index <= FOCAL_RUNTIME_PICTURES_ICONS_HEIGHT; ++index) {
        const struct Focal_VectorAsset more[] = {
            {X70_ICON_CAMERA, index, 0, 0}, {X70_ICON_LOCK, index, 0, 0}, {X70_ICON_WIFI, index, 0, 0},
        };
        cells = cache->count;
        generation = artwork->generation(cache, 0);
        (void)artwork->prepare(more, 3);
        /* A new cell changes the page's bytes and its generation; a
         * request that adds none changes neither. */
        assert((cache->count != cells) == (artwork->generation(cache, 0) != generation));
    }
    assert(state->full > 0 && cache->count <= X70_VECTORS_MAX && state->cells == cache->count);
    assert(state->rows <= X70_VECTORS_NATIVE_PAGE);
    assert(x70_vectors_find(cache, X70_ICON_CHECK, 22) == check);
    assert(ink(cache, check, &ring) > 0 && !ring);
    return 0;
}
