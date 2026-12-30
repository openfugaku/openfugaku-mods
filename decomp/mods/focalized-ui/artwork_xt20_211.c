#include "artwork_xt20_211.h"
#include "xpp/row_artwork.h"
#include "xpp/xpp_focal_body.h"
#include "focal_assets.h"
#include "graphics_budget.h"
#include "x70_icons.h"
#include "x70_icons_cpu.h"
#include "artwork_xt20_211_roles.generated.h"
#include "../lib/vectors/xpp/include/xpp_vectors.h"
#include "xt20_lut_ui.h"
#include <stdint.h>
#include <string.h>

extern int FM_XppFocal_qArtwork(unsigned int id);
/* lib/xpp-gl (xpp_gl.h): the artwork record live view waits for. */
extern volatile unsigned int xpp_gl_artwork_wait_record;
/* The aspect mod's IMAGE SIZE badge cells (lib/menu-stock-choices/image-size-xt3): the stock boxed
 * size letter with its cell cropped to the drawn badge. They are monochrome
 * menu artwork, so they take the same mask/tint palette as the Q values; the
 * weak ids are 0 on a card without the aspect mod. */
extern char FM_XppImageSize_l_badge__xpp_icon_id[] __attribute__((weak));
extern char FM_XppImageSize_m_badge__xpp_icon_id[] __attribute__((weak));
extern char FM_XppImageSize_s_badge__xpp_icon_id[] __attribute__((weak));

static int aspect_size_badge(unsigned int id)
{
    return id && (id == (unsigned int)(uintptr_t)FM_XppImageSize_l_badge__xpp_icon_id ||
                  id == (unsigned int)(uintptr_t)FM_XppImageSize_m_badge__xpp_icon_id ||
                  id == (unsigned int)(uintptr_t)FM_XppImageSize_s_badge__xpp_icon_id);
}

extern int Focalized_xt20ImageQualityArtworkMask(unsigned int id);

static int stock_mask(unsigned int id)
{
    return FM_XppFocal_qArtwork(id) || Focalized_xt20ImageQualityArtworkMask(id) ||
        aspect_size_badge(id) || FM_XppFocal_rowIconArtwork(id);
}

struct xt20_stock_role {
    const char *name;
    unsigned int resource_id;
};

static const struct xt20_stock_role stock_roles[] = {
    {"list-item", FOCALIZED_XT20_RESOURCE_LIST_ITEM},
    {"popup-choice", FOCALIZED_XT20_RESOURCE_POPUP_CHOICE},
    {"popup-title", FOCALIZED_XT20_RESOURCE_POPUP_TITLE},
    {"full-page", FOCALIZED_XT20_RESOURCE_FULL_PAGE},
};

unsigned int FM_XppFocal_BodyOwnedRole(enum FM_XppArtworkRole role)
{
    switch (role) {
    case FM_XPP_ARTWORK_CHECKMARK: return X70_ICON_CHECK;
    case FM_XPP_ARTWORK_DISCLOSURE: return X70_ICON_DISCLOSURE;
    }
    return 0;
}

unsigned int Focalized_xt20_211MissingResourceRoleCount(void)
{
    unsigned int missing = 0;
    for (unsigned int i = 0; i < sizeof stock_roles / sizeof stock_roles[0]; ++i)
        missing += stock_roles[i].resource_id == 0;
    return missing;
}

unsigned int Focalized_xt20_211ResourceArtwork(unsigned int resource_id)
{
    for (unsigned int i = 0; i < sizeof stock_roles / sizeof stock_roles[0]; ++i)
        if (stock_roles[i].resource_id && stock_roles[i].resource_id == resource_id)
            return resource_id;
    return 0;
}

/* Stock artwork is exported with a full-canvas bounds plate as its first path
 * and black ink outlined in red. Stock's menu palette keeps the ink alone, so
 * the plate is never part of the picture: clear it here for every stock
 * artwork Focal prepares. Q values and Q editor badges (tint) additionally go
 * through the mask palette, which drops the red outline and keeps the ink as
 * coverage tinted by the component's image color. */
static int prepare_plate(const void *resource, void *scratch,
                         unsigned int capacity, const void **prepared, int tint)
{
    const unsigned int *header = resource;
    unsigned int bytes, paths_offset, i;
    unsigned int *paints, *first_path;
    if (!resource || !scratch || !prepared || capacity < 56u ||
        header[0] != 0x46465647u || header[7] || header[5] < 2u || !header[6] ||
        header[6] > (capacity - 56u) / 36u)
        return -1;
    bytes = 56u + header[6] * 36u;
    paths_offset = bytes;
    for (i = 0; i < header[6]; ++i) {
        const unsigned int *paint = (const void *)((const unsigned char *)resource + 56u + i * 36u);
        if (paint[1] != 0x1b00u || paint[5] != 0x3f800000u) return -1;
    }
    for (i = 0; i < header[5]; ++i) {
        const unsigned int *path;
        unsigned int segments;
        if (52u > capacity - bytes) return -1;
        path = (const void *)((const unsigned char *)resource + bytes);
        bytes += 52u;
        if ((path[0] & ~3u) || ((path[0] & 1u) && path[3] >= header[6]) ||
            ((path[0] & 2u) && path[4] >= header[6]) || path[11] > capacity - bytes)
            return -1;
        segments = path[11] & ~3u;
        if (capacity - bytes - segments < 4u) return -1;
        bytes += segments + 4u;
        if (path[12] > capacity - bytes) return -1;
        bytes += path[12];
    }
    first_path = (void *)((unsigned char *)scratch + paths_offset);
    memcpy(scratch, resource, bytes);
    if (first_path[0] != 0u || first_path[11] != 5u || first_path[12] != 32u) return -1;
    first_path[0] = 0;
    if (!tint) {
        *prepared = scratch;
        return 0;
    }
    paints = (void *)((unsigned char *)scratch + 56u);
    for (i = 0; i < header[6]; ++i) {
        unsigned int *paint = paints + i * 9u;
        if (paint[2] == 0x3f800000u && !paint[3] && !paint[4]) paint[5] = 0u;
        paint[2] = paint[3] = paint[4] = 0x3f800000u;
    }
    *prepared = scratch;
    return 0;
}

/* Drop stroke/fill passes whose solid paint was cleared to alpha 0 under
 * SRC_OVER (blend != 0): blending alpha 0 is a no-op, while keeping an outline
 * stroke active runs the full stroke rasterizer on every scanline for nothing. */
static void strip_transparent_passes(void *scratch)
{
    unsigned int *header = scratch;
    unsigned int path_count = header[5], paint_count = header[6], i;
    const unsigned int *paints = (const unsigned int *)((const unsigned char *)scratch + 56u);
    unsigned char *cursor = (unsigned char *)scratch + 56u + paint_count * 36u;
    for (i = 0; i < path_count; ++i) {
        unsigned int *path = (unsigned int *)cursor;
        if (path[2] != 0u) {
            if ((path[0] & 1u) && path[3] < paint_count && paints[path[3] * 9u + 5u] == 0u)
                path[0] &= ~1u;
            if ((path[0] & 2u) && path[4] < paint_count && paints[path[4] * 9u + 5u] == 0u)
                path[0] &= ~2u;
        }
        cursor += 52u + (path[11] & ~3u) + 4u + path[12];
    }
}

static int prepare_stock(unsigned int id, const void *resource, void *scratch,
                         unsigned int capacity, const void **prepared, unsigned int *first_path)
{
    if (id == XPP_FN_DIAGRAM_ARTWORK) {
        /* The first four paths form the opaque stock panel and its edges.
         * The camera schematic starts at path four in this body resource. */
        *first_path = XPP_FN_DIAGRAM_FIRST_PATH;
        return 0;
    }
    if (stock_mask(id)) {
        /* Plate-and-ink artwork loses its bounds plate and keeps the ink. The
         * stock-plate template's pictograms (the mod setting icons) have no
         * separate plate: their one even-odd path is the picture, so the ink
         * pass keeps it and the row's tint draws it. */
        if (!x70_vectors_prepare_mask(resource, scratch, capacity, prepared) ||
            !prepare_plate(resource, scratch, capacity, prepared, 1) ||
            !x70_vectors_prepare_ink(resource, scratch, capacity, prepared))
            strip_transparent_passes(scratch);
        return 0;
    }
    (void)prepare_plate(resource, scratch, capacity, prepared, 0);
    return 0;
}

/* ---- The LUT canister --------------------------------------------------
 *
 * The prototype's lut-badge.svg at 46 by 46: a film canister whose LUT
 * lettering and two sprocket holes are cut out (even-odd). Rasterized once
 * into the owned-icon atlas, like lib/icons' icons, and tinted by the cell
 * that draws it. */
struct lut_point { float x, y; };

static const struct lut_point lut_outer[] = {
    {3, 9}, {9, 9}, {9, 6}, {20, 6}, {20, 10}, {43, 10}, {43, 23},
    {37, 30}, {37, 39}, {3, 39}, {3, 35}, {5, 35}, {5, 13}, {3, 13},
};
static const struct lut_point lut_letter_l[] = {
    {9, 17}, {12, 17}, {12, 31}, {17, 31}, {17, 34}, {9, 34},
};
static const struct lut_point lut_letter_u[] = {
    {19, 17}, {22, 17}, {22, 30}, {22.3f, 31.2f}, {23.5f, 31.8f},
    {24.7f, 31.2f}, {25, 30}, {25, 17}, {28, 17}, {28, 30},
    {27.8f, 33.2f}, {25.5f, 35.2f}, {21.5f, 35.2f}, {19.2f, 33.2f}, {19, 30},
};
static const struct lut_point lut_letter_t[] = {
    {29, 17}, {38, 17}, {38, 20}, {35, 20}, {35, 34}, {32, 34}, {32, 20}, {29, 20},
};
static const struct lut_point lut_hole_a[] = {{35, 13}, {37, 13}, {37, 15}, {35, 15}};
static const struct lut_point lut_hole_b[] = {{39, 13}, {41, 13}, {41, 15}, {39, 15}};

struct lut_polygon { const struct lut_point *points; unsigned int count; };

static const struct lut_polygon lut_polygons[] = {
    {lut_outer, sizeof lut_outer / sizeof lut_outer[0]},
    {lut_letter_l, sizeof lut_letter_l / sizeof lut_letter_l[0]},
    {lut_letter_u, sizeof lut_letter_u / sizeof lut_letter_u[0]},
    {lut_letter_t, sizeof lut_letter_t / sizeof lut_letter_t[0]},
    {lut_hole_a, sizeof lut_hole_a / sizeof lut_hole_a[0]},
    {lut_hole_b, sizeof lut_hole_b / sizeof lut_hole_b[0]},
};

static int lut_edge_crosses(const struct lut_point *a, const struct lut_point *b,
                            float x, float y)
{
    if ((a->y > y) == (b->y > y)) return 0;
    return x < (b->x - a->x) * (y - a->y) / (b->y - a->y) + a->x;
}

static int lut_canister_inside(float x, float y)
{
    int inside = 0;
    for (unsigned int p = 0; p < sizeof lut_polygons / sizeof lut_polygons[0]; ++p) {
        const struct lut_polygon *polygon = &lut_polygons[p];
        for (unsigned int i = 0, j = polygon->count - 1u; i < polygon->count; j = i++)
            if (lut_edge_crosses(&polygon->points[j], &polygon->points[i], x, y))
                inside = !inside;
    }
    return inside;
}

/* Four by four samples per texel: the canister's edges read smooth at the
 * 42 px card size and the 46 px picker size. */
static unsigned char lut_canister_alpha(unsigned int x, unsigned int y,
                                        unsigned int width, unsigned int height)
{
    unsigned int covered = 0;
    for (unsigned int sy = 0; sy < 4; ++sy)
        for (unsigned int sx = 0; sx < 4; ++sx) {
            const float u = ((float)x + ((float)sx + 0.5f) / 4.0f) * 46.0f /
                (float)width;
            const float v = ((float)y + ((float)sy + 0.5f) / 4.0f) * 46.0f /
                (float)height;
            covered += (unsigned int)lut_canister_inside(u, v);
        }
    return (unsigned char)((covered * 255u + 8u) / 16u);
}

static int lut_badge_measure(unsigned int id, unsigned int height, unsigned int *width)
{
    if (id != XT20_LUT_BADGE_ID || !width) return -1;
    *width = height;
    return 0;
}

static struct x70_vectors *lut_badge_atlas;

static int lut_badge_draw(const struct x70_vector *entries, unsigned int count,
                          unsigned int page)
{
    unsigned char row[X70_VECTORS_MAX_SIZE + 2];
    for (unsigned int i = 0; i < count; ++i) {
        const struct x70_vector *entry = &entries[i];
        if (entry->page != page) continue;
        const unsigned int width = (unsigned int)entry->w + 2u;
        const unsigned int height = (unsigned int)entry->h + 2u;
        for (unsigned int y = 0; y < height; ++y) {
            for (unsigned int x = 0; x < width; ++x)
                row[x] = !x || x + 1u == width || !y || y + 1u == height ? 0 :
                    lut_canister_alpha(x - 1u, y - 1u, (unsigned int)entry->w,
                                       (unsigned int)entry->h);
            if (x70_icons_atlas_upload_row(lut_badge_atlas, entry, row, width, y))
                return -1;
        }
    }
    return 0;
}

int xt20_lut_badge_ensure(struct x70_vectors *vectors, unsigned int id,
                          unsigned int height)
{
    const unsigned int ids[1] = {id};
    lut_badge_atlas = vectors;
    const int result = x70_vectors_ensure_with(vectors, ids, 1, height,
                                               lut_badge_measure, lut_badge_draw);
    lut_badge_atlas = 0;
    return result;
}

static int ensure_artwork(struct x70_vectors *vectors, const struct Focal_VectorAsset *assets,
                          unsigned int count, unsigned int height)
{
    if (!vectors || (count && !assets)) return -1;
    for (unsigned int i = 0; i < count; ++i) {
        unsigned int id = assets[i].id;
        unsigned int source = x70_vectors_shadow_source(id);
        unsigned int resource_id = source ? source : id;
        int result;
        if (resource_id == XT20_LUT_BADGE_ID) {
            result = xt20_lut_badge_ensure(vectors, id, height);
        } else if ((resource_id >> 24) == 0xffu) {
            struct x70_vector_request request = {
                .id = id, .width = assets[i].width, .paint_set = assets[i].paint_set,
            };
            result = source ? xpp_vectors_ensure_stock_shadow(vectors, &id, 1, height) :
                xpp_vectors_ensure_stock_with(vectors, &request, 1, height, prepare_stock);
        } else {
            result = x70_icons_ensure(vectors, &id, 1, height);
        }
        if (result) {
            xpp_gl_artwork_wait_record = id;
            return result;
        }
        if (xpp_gl_artwork_wait_record == id) xpp_gl_artwork_wait_record = 0;
    }
    return 0;
}

static int colored(unsigned int id, unsigned int paint_set)
{
    (void)paint_set;
    /* Stock icons and the mod badges above the stock last id keep authored
     * colours (the film logos): give them the RGBA4 artwork atlas. Q artwork,
     * the image-quality masks and the IMAGE SIZE badges are monochrome menu
     * artwork and keep their mask/tint path (white ink over the row). */
    return (id >> 24) == 0xffu && !stock_mask(id);
}

const struct Focal_Artwork Focalized_artwork = {
    .ensure = ensure_artwork,
    .colored = colored,
    .budget_bytes = FOCALIZED_ARTWORK_BUDGET_BYTES,
    /* One new artwork cell per frame bounds the raster work a frame adds. */
    .cells_per_frame = 1,
    /* A stock resource the X-T20 cannot draw stays missing (-113 otherwise). */
    .keep_failed_missing = 1,
};
