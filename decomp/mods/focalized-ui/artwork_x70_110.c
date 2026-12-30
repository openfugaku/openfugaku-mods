#include "target_facts.generated.h"
#include "resources.h"
#include "api.h"
#include "assets_x70_110.h"
#include "assets.h"
#include "Artwork.h"
#include "menu_rows.h"
#include "x70_action_resources.h"
#include "x70_vectors.h"
#include "fn_diagram_kind.h"
#if FOCALIZED_FN_DIAGRAM_DRAWN
#include "packed_artwork.h"
#endif
#include "focal_assets.h"
#include "x70_icons.h"
#include "graphics_budget.h"
#include "x70_bitmaps.h"
#include "stock_artwork_paints_x70_110.h"
#include "x70_resources.h"
#include "api.h"

/* One bit per paint set the shooting display registered: those draw in
 * their own colors, as stock maps them. */
static unsigned long long stock_paint_sets;
_Static_assert(X70_VECTORS_PAINT_SET_MAX <= 64, "one bit per paint set");
/* The film editor's icons, when the image carries it; this default claims
 * none. */
__attribute__((weak)) int film_icon_editor_prepare_vector(unsigned int id, const void *resource,
                                                          void *scratch, unsigned int capacity,
                                                          const void **prepared)
{
    (void)id;
    (void)resource;
    (void)scratch;
    (void)capacity;
    (void)prepared;
    return 0;
}

/* Stock's shooting display can show any number of color combinations; it
 * leaves this many sets for the menus' fixed colors (Q, pickers, stock
 * places). When its share is full, the frame falls back to stock. */
#define MENU_PAINT_SETS 16u

unsigned int Focalized_stockPaintSet(const struct x70_vector_paints *paints)
{
    int set = x70_vectors_paint_set_within(paints, X70_VECTORS_PAINT_SET_MAX - MENU_PAINT_SETS);
    if (set <= 0) return 0;
    stock_paint_sets |= 1ull << (set - 1);
    return (unsigned int)set;
}

/* Artwork drawn in its own colors: the mod bitmap declarations whose recipe
 * fixes colors, the palette-8 indicators in their place's yellow, and stock
 * vectors in the shooting display's paint sets. Every other stock vector is
 * one ink from its place. */
int Focalized_x70ColoredArtwork(unsigned int id, unsigned int paint_set)
{
    return x70_bitmap_fixed_colors(id) || (!paint_set && Focalized_stockIndicator(id)) ||
        (paint_set && paint_set <= X70_VECTORS_PAINT_SET_MAX && (stock_paint_sets >> (paint_set - 1u) & 1u));
}

unsigned int Focalized_x70ArtworkId(unsigned int resource)
{
    const struct x70_bitmap_text_icon *decoration = x70_bitmap_text_icon(resource);
    return x70_bitmap_resource(resource) ? resource :
        decoration ? decoration->bitmap_id : x70_action_resource_artwork(resource);
}

void Focalized_x70ResolveArtwork(unsigned int resource, struct Focal_ResolvedArtwork *out)
{
    *out = (struct Focal_ResolvedArtwork){0};
    out->id = Focalized_x70ArtworkId(resource);
    if (out->id > FOCALIZED_ENCODING_GLYPH_LAST) {
        out->height = ov48b_bitmap_height(out->id);
        if (x70_vectors_measure(out->id, out->height, &out->width))
            out->width = ov48b_bitmap_width(out->id);
        out->kind = Focalized_x70ColoredArtwork(out->id, 0) ?
            FOCAL_ARTWORK_FIXED_COLOR : FOCAL_ARTWORK_VECTOR;
    } else {
        Focalized_menuTextSet(&out->text, x70_action_resource_caption(resource, 0));
        if (out->id >= FOCALIZED_ENCODING_GLYPH_FIRST && !out->text.utf8[3])
            out->kind = FOCAL_ARTWORK_GLYPH;
        else if (out->text.utf8[0])
            out->kind = FOCAL_ARTWORK_CAPTION;
    }
}

/* A stock vector's place supplies its three colors. The component's paint
 * set wins when it asks for a specific place (Q's tile values); otherwise
 * the resource's stock place does. The renderer maps them where stock's
 * gradient sets each paint, so the resource stays resident and unmodified. */
int Focalized_x70PrepareVector(const struct x70_vector *entry, const void **resource,
                               const struct x70_vector_paints **paints)
{
    /* The film editor assembles its icons; each is drawn before the next is
     * prepared. */
    static unsigned int artwork[1024];
    const struct x70_vector_paints *place;
    if (!entry) return 0;
    {
        const int film = film_icon_editor_prepare_vector(entry->id, *resource, artwork,
                                                         sizeof artwork, resource);
        if (film) return film < 0 ? film : 0;
    }
    if (x70_bitmap_fixed_colors(entry->id)) return 0;
    place = entry->paint_set ? x70_vectors_paint_set_colors(entry->paint_set) :
        Focalized_stockPlacePaints(Focalized_stockPlace(entry->id));
    if (place) *paints = place;
    return 0;
}

static int draw(const struct x70_vector *entries, unsigned int count,
                 unsigned int page)
{
#if FOCALIZED_FN_DIAGRAM_DRAWN
    return Focalized_drawVectorsWithPacked(entries, count, page, Focalized_x70PrepareVector);
#else
    return x70_vectors_stock_draw_with(entries, count, page, Focalized_x70PrepareVector);
#endif
}

int Focalized_x70EnsureVectors(struct x70_vectors *vectors,
                             const struct Focal_VectorAsset *assets, unsigned int count,
                             unsigned int height)
{
    struct x70_vector_request requests[X70_VECTORS_MAX];
    unsigned int i;
    if (!vectors || (count && !assets) || count > X70_VECTORS_MAX) return -1;
    for (i = 0; i < count; ++i)
        requests[i] = (struct x70_vector_request){assets[i].id, assets[i].paint_set,
                                                  assets[i].width};
    for (i = 0; i < count; ++i) if (x70_vectors_shadow_source(assets[i].id)) break;
    if (i == count)
        return x70_vectors_ensure_painted_with(vectors, requests, count, height,
                                               x70_vectors_measure, draw);
    for (i = 0; i < count; ++i) {
        int result = x70_vectors_shadow_source(assets[i].id) ?
            x70_vectors_ensure_shadow_with(vectors, &assets[i].id, 1, height,
                                           x70_vectors_measure, draw) :
            x70_vectors_ensure_painted_with(vectors, &requests[i], 1, height,
                                            x70_vectors_measure, draw);
        if (result) return -1;
    }
    return 0;
}

/* Owned icons rasterize through lib/icons, stock vectors from resources. */
static int ensure_artwork(struct x70_vectors *vectors,
                          const struct Focal_VectorAsset *assets,
                          unsigned int count, unsigned int height)
{
    unsigned int ids[X70_VECTORS_MAX];
    if (!vectors || (count && !assets) || count > X70_VECTORS_MAX) return -1;
    unsigned int source = count ? x70_vectors_shadow_source(assets[0].id) : 0;
    unsigned int id = source ? source : (count ? assets[0].id : 0);
    if (count && (x70_icons_outline_source(id) || x70_icons_turns(id) || id >> 24 == 0xfeu)) {
        for (unsigned int i = 0; i < count; ++i) ids[i] = assets[i].id;
        return x70_icons_ensure(vectors, ids, count, height);
    }
    return Focalized_x70EnsureVectors(vectors, assets, count, height);
}

const struct Focal_Artwork Focalized_artwork = {
    .ensure = ensure_artwork,
    .colored = Focalized_x70ColoredArtwork,
    .budget_bytes = FOCALIZED_ARTWORK_BUDGET_BYTES,
};
