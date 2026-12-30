/* The straight-alpha resolve list: which damaged pixels a batch can still
 * leave as premultiplied color. A wrong list shows as wrong colors at
 * translucent edges on the camera, so every case checks the exact
 * rectangles, that the list stays inside the damage, and that its entries
 * never overlap (a pixel is converted once). */
#include "focal_layer_gl_occlusion.h"
#include "utest.h"
#include <stdio.h>
#include <string.h>

static int *check_result;

#define CHECK(condition) do { \
    int *utest_result = check_result; \
    EXPECT_TRUE(condition); \
} while (0)

enum { WIDTH = 128, HEIGHT = 96 };
static struct Focal_LayerGL batch;

/* A paint 0xAABBGGRR: alpha in the top byte, as the builder stores it. */
#define PAINT(a, r, g, b) (((unsigned int)(a) << 24) | ((unsigned int)(b) << 16) | \
                           ((unsigned int)(g) << 8) | (unsigned int)(r))

static void reset(void)
{
    memset(&batch, 0, sizeof batch);
    /* The solid tile's white texel: solid paint samples it at (1,1). */
    batch.atlas[FOCAL_LAYER_GL_ATLAS + 1] = 255;
}

/* One quad from (x,y) to (x+w,y+h), uniformly painted, sampling the atlas
 * texel (u,v). Solid paint uses (1,1); glyphs, shapes and images sample
 * their own cells. */
static void quad_at(int x, int y, int width, int height, unsigned int paint,
                    unsigned int texture, int u, int v)
{
    const unsigned int index = batch.quads++;
    struct Focal_LayerGLVertex *corner = &batch.vertices[index * 4];
    corner[0] = (struct Focal_LayerGLVertex){
        .x = (short)x, .y = (short)y, .u = (short)u, .v = (short)v,
        .rgba = {(unsigned char)paint, (unsigned char)(paint >> 8),
                 (unsigned char)(paint >> 16), (unsigned char)(paint >> 24)}};
    corner[1] = corner[0]; corner[1].x = (short)(x + width);
    corner[2] = corner[1]; corner[2].y = (short)(y + height);
    corner[3] = corner[0]; corner[3].y = (short)(y + height);
    batch.spans[batch.span_count++] = (struct Focal_LayerGLSpan){
        .first = (unsigned short)index, .count = 1, .texture = (unsigned short)texture,
        .clip = {0, 0, WIDTH, HEIGHT}};
}

/* The image drawer's id for this run; the resolve pass reads it weakly. */
static int image_drawer;
int Focal_LayerGL_imageDrawerId(void) { return image_drawer; }

/* One custom-drawer item with this box and scissor. */
static void custom_at(unsigned int id, short x0, short y0, short x1, short y1,
                      short s0, short s1, short s2, short s3, int split)
{
    const unsigned int index = batch.custom_count++;
    batch.custom[index] = (struct Focal_LayerGLCommand){
        .id = id, .frame = {
            .box = {x0, y0, x1, y1}, .scissor = {s0, s1, s2, s3}, .opacity = 1,
            .split_filter = split ? (const struct Focal_LayerGLFilter *)&batch : 0,
        }};
    batch.spans[batch.span_count++] = (struct Focal_LayerGLSpan){
        .first = (unsigned short)index, .count = 1, .texture = FOCAL_LAYER_GL_CUSTOM_TEXTURE,
        .clip = {0, 0, WIDTH, HEIGHT}};
}

static struct FM_GLDamage viewport(void)
{
    return (struct FM_GLDamage){.left = 0, .top = 0, .right = WIDTH, .bottom = HEIGHT};
}

static int resolve_into(struct FM_GLDamage *damage)
{
    return Focal_LayerGL_resolveDamage(&batch, WIDTH, HEIGHT, damage);
}

static int same(const struct FM_Rect *a, const struct FM_Rect *b)
{
    return a->left == b->left && a->top == b->top &&
           a->right == b->right && a->bottom == b->bottom;
}

/* The list holds exactly these rectangles, in any order. */
static int lists(const struct FM_GLDamage *damage, const struct FM_Rect *want,
                 unsigned int count)
{
    unsigned int i, j, used = 0;
    if (!damage->resolve_known || damage->resolve_count != count) return 0;
    for (i = 0; i < count; ++i) {
        for (j = 0; j < damage->resolve_count; ++j)
            if (!(used & (1u << j)) && same(&damage->resolve[j], &want[i])) break;
        if (j == damage->resolve_count) return 0;
        used |= 1u << j;
    }
    return 1;
}

/* The list stays inside the damage and never lists a pixel twice. */
static int sound(const struct FM_GLDamage *damage)
{
    const unsigned int count = damage->count ? damage->count : 1u;
    const struct FM_Rect bounds = {
        damage->left, damage->top, damage->right, damage->bottom};
    unsigned int i, j;
    for (i = 0; i < damage->resolve_count; ++i) {
        const struct FM_Rect *r = &damage->resolve[i];
        int inside = 0;
        if (r->right <= r->left || r->bottom <= r->top) return 0;
        for (j = 0; j < count; ++j) {
            const struct FM_Rect rect = damage->count ?
                damage->rectangles[j] : bounds;
            if (r->left >= rect.left && r->top >= rect.top &&
                r->right <= rect.right && r->bottom <= rect.bottom) inside = 1;
        }
        if (!inside) return 0;
        for (j = i + 1; j < damage->resolve_count; ++j) {
            const struct FM_Rect *other = &damage->resolve[j];
            if (r->left < other->right && other->left < r->right &&
                r->top < other->bottom && other->top < r->bottom) return 0;
        }
    }
    return 1;
}

static int listed(const struct FM_GLDamage *damage, int x, int y)
{
    unsigned int i;
    for (i = 0; i < damage->resolve_count; ++i) {
        const struct FM_Rect *r = &damage->resolve[i];
        if (x >= r->left && x < r->right && y >= r->top && y < r->bottom) return 1;
    }
    return 0;
}

/* A full-screen black shade needs no conversion: premultiplied black is
 * straight black, and the alpha byte is all the display keeps. */
UTEST(resolve, black_shade_lists_nothing)
{
    check_result = utest_result;
    struct FM_GLDamage damage = viewport();
    reset();
    quad_at(0, 0, WIDTH, HEIGHT, PAINT(128, 0, 0, 0), 0, 1, 1);
    CHECK(resolve_into(&damage));
    CHECK(lists(&damage, 0, 0));
    CHECK(sound(&damage));
}

/* A colored shade under an opaque panel is alpha 255 wherever it was
 * translucent: nothing to convert. */
UTEST(resolve, opaque_panel_hides_colored_shade)
{
    check_result = utest_result;
    struct FM_GLDamage damage = viewport();
    reset();
    quad_at(0, 0, WIDTH, HEIGHT, PAINT(128, 0x40, 0x80, 0xff), 0, 1, 1);
    quad_at(0, 0, WIDTH, HEIGHT, PAINT(255, 0x20, 0x20, 0x20), 0, 1, 1);
    CHECK(Focal_LayerGL_coversDamage(&batch, WIDTH, HEIGHT, &damage));
    CHECK(resolve_into(&damage));
    CHECK(lists(&damage, 0, 0));
    CHECK(sound(&damage));
}

/* Glyph coverage tinted with a color leaves translucent ink: the text's own
 * boxes, aligned outward to the tiles the backing stores, nothing more. */
UTEST(resolve, text_over_nothing_lists_its_boxes)
{
    check_result = utest_result;
    const struct FM_Rect want[] = {{16, 8, 32, 24}};
    struct FM_GLDamage damage = viewport();
    reset();
    quad_at(17, 9, 6, 14, PAINT(255, 0xff, 0xff, 0xff), 1, 8, 8);
    quad_at(24, 9, 7, 14, PAINT(255, 0xff, 0xff, 0xff), 1, 8, 8);
    CHECK(resolve_into(&damage));
    CHECK(lists(&damage, want, 1));
    CHECK(sound(&damage));
}

/* Text on an opaque panel is opaque: the cover contains every glyph pixel. */
UTEST(resolve, text_on_opaque_panel_lists_nothing)
{
    check_result = utest_result;
    struct FM_GLDamage damage = viewport();
    reset();
    quad_at(8, 4, 48, 40, PAINT(255, 0x20, 0x20, 0x20), 0, 1, 1);
    quad_at(17, 9, 6, 14, PAINT(255, 0xff, 0xff, 0xff), 1, 8, 8);
    quad_at(24, 9, 7, 14, PAINT(255, 0xff, 0xff, 0xff), 1, 8, 8);
    CHECK(resolve_into(&damage));
    CHECK(lists(&damage, 0, 0));
    CHECK(sound(&damage));
}

/* A translucent colored panel needs conversion over its own rectangle. */
UTEST(resolve, colored_panel_lists_its_rectangle)
{
    check_result = utest_result;
    const struct FM_Rect want[] = {{8, 8, 40, 32}};
    struct FM_GLDamage damage = viewport();
    reset();
    quad_at(8, 8, 32, 24, PAINT(247, 0x30, 0x60, 0x90), 0, 1, 1);
    CHECK(resolve_into(&damage));
    CHECK(lists(&damage, want, 1));
    CHECK(sound(&damage));
}

/* Layer opacity is already in the vertex alpha: a faded layer's rectangle is
 * translucent even though its paint was opaque. */
UTEST(resolve, faded_layer_lists_its_rectangle)
{
    check_result = utest_result;
    const struct FM_Rect want[] = {{16, 8, 32, 32}};
    struct FM_GLDamage damage = viewport();
    reset();
    quad_at(17, 9, 14, 22, PAINT(128, 0xd0, 0x40, 0x20), 0, 1, 1);
    CHECK(resolve_into(&damage));
    CHECK(lists(&damage, want, 1));
    CHECK(sound(&damage));
}

/* A black shade over colored text lists the text, not the shade. */
UTEST(resolve, black_shade_over_colored_text)
{
    check_result = utest_result;
    const struct FM_Rect want[] = {{16, 8, 32, 24}};
    struct FM_GLDamage damage = viewport();
    reset();
    quad_at(17, 9, 6, 14, PAINT(200, 0xff, 0x80, 0x00), 1, 8, 8);
    quad_at(24, 9, 7, 14, PAINT(200, 0xff, 0x80, 0x00), 1, 8, 8);
    quad_at(0, 0, WIDTH, HEIGHT, PAINT(160, 0, 0, 0), 0, 1, 1);
    CHECK(resolve_into(&damage));
    CHECK(lists(&damage, want, 1));
    CHECK(sound(&damage));
}

/* A rounded opaque shape has anti-aliased edges: its bounds convert, since
 * its corner pixels are neither opaque nor black. */
UTEST(resolve, rounded_opaque_shape_lists_its_bounds)
{
    check_result = utest_result;
    const struct FM_Rect want[] = {{8, 8, 40, 32}};
    struct FM_GLDamage damage = viewport();
    reset();
    quad_at(8, 8, 32, 24, PAINT(255, 0xff, 0xff, 0xff), 0, 4, 4);
    CHECK(resolve_into(&damage));
    CHECK(lists(&damage, want, 1));
    CHECK(sound(&damage));
}

/* Artwork and images are RGBA pages: they can be colored whatever their
 * tint says, so they always list. */
UTEST(resolve, image_lists_even_with_a_black_tint)
{
    check_result = utest_result;
    const struct FM_Rect want[] = {{16, 8, 48, 32}};
    struct FM_GLDamage damage = viewport();
    reset();
    quad_at(16, 8, 32, 24, PAINT(128, 0, 0, 0),
            FOCAL_LAYER_GL_VECTOR_TEXTURE, 0, 0);
    CHECK(resolve_into(&damage));
    CHECK(lists(&damage, want, 1));
    CHECK(sound(&damage));
}

/* An image still waiting for its artwork shows only its tint: an icon's
 * shadow, tinted black, lists nothing, and a white icon lists its box. The
 * renderer makes the list then, before Focal_LayerGL_resolveImages. */
UTEST(resolve, image_waiting_for_artwork_lists_by_its_tint)
{
    check_result = utest_result;
    const struct FM_Rect want[] = {{16, 8, 48, 32}};
    struct FM_GLDamage damage = viewport();
    reset();
    quad_at(16, 8, 32, 24, PAINT(128, 0, 0, 0), 0, 0, 0);
    CHECK(resolve_into(&damage));
    CHECK(lists(&damage, 0, 0));

    damage = viewport();
    reset();
    quad_at(16, 8, 32, 24, PAINT(128, 255, 255, 255), 0, 0, 0);
    CHECK(resolve_into(&damage));
    CHECK(lists(&damage, want, 1));
}

/* An image still waiting for its artwork covers nothing, however opaque its
 * tint: the covers listed then stay right for the draw, after
 * Focal_LayerGL_resolveImages. */
UTEST(resolve, image_waiting_for_artwork_is_no_cover)
{
    check_result = utest_result;
    struct Focal_LayerGLOcclusion occlusion;
    reset();
    quad_at(0, 0, WIDTH, HEIGHT, PAINT(255, 0xff, 0xff, 0xff), 0, 0, 0);
    Focal_LayerGLOcclusion_init(&occlusion, &batch, WIDTH, HEIGHT);
    CHECK(occlusion.count == 0);
}

/* Only the damaged part of a translucent panel converts. */
UTEST(resolve, damage_clips_the_list)
{
    check_result = utest_result;
    const struct FM_Rect want[] = {{16, 8, 40, 32}};
    struct FM_GLDamage damage = {
        .left = 16, .top = 8, .right = 40, .bottom = 32,
        .rectangles = {{16, 8, 40, 32}}, .count = 1};
    reset();
    quad_at(0, 0, WIDTH, HEIGHT, PAINT(120, 0x10, 0x20, 0x30), 0, 1, 1);
    CHECK(resolve_into(&damage));
    CHECK(lists(&damage, want, 1));
    CHECK(sound(&damage));
}

/* More translucent pieces than the list holds: neighbours merge and the list
 * still covers every one of them. Even and odd bands use different tile
 * columns, so no two bands ever share a span and nothing merges away. */
UTEST(resolve, overflow_still_covers_every_pixel)
{
    enum { BANDS = HEIGHT / 8, PIECES = 96 };
    struct FM_GLDamage damage = viewport();
    int piece, x, y;
    check_result = utest_result;
    reset();
    for (piece = 0; piece < PIECES; ++piece) {
        const int band = piece / 8, column = (piece % 8) * 2 + band % 2;
        quad_at(column * 8, band * 8, 8, 8, PAINT(180, 0x10 + piece, 0x40, 0x80), 0, 1, 1);
    }
    CHECK(BANDS == 12);
    CHECK(resolve_into(&damage));
    CHECK(damage.resolve_known);
    CHECK(damage.resolve_count == FM_GL_RESOLVE_RECTS);
    CHECK(sound(&damage));
    for (piece = 0; piece < PIECES; ++piece) {
        const int band = piece / 8, column = (piece % 8) * 2 + band % 2;
        for (y = band * 8; y < band * 8 + 8; ++y)
            for (x = column * 8; x < column * 8 + 8; ++x)
                if (!listed(&damage, x, y)) {
                    fprintf(stderr, "overflow lost pixel %d,%d\n", x, y);
                    CHECK(0);
                }
    }
}

/* An opaque solid rectangle converts nothing. */
UTEST(resolve, opaque_solid_rectangle_lists_nothing)
{
    check_result = utest_result;
    struct FM_GLDamage damage = viewport();
    reset();
    quad_at(8, 8, 32, 24, PAINT(255, 0x40, 0x60, 0x80), 0, 1, 1);
    CHECK(resolve_into(&damage));
    CHECK(lists(&damage, 0, 0));
}

/* A custom drawer paints with its own GL state: the list is unknown, and the
 * display keeps converting the whole damage. */
UTEST(resolve, custom_item_is_unknown)
{
    check_result = utest_result;
    struct FM_GLDamage damage = viewport();
    reset();
    quad_at(8, 8, 32, 24, PAINT(128, 0x40, 0x60, 0x80), FOCAL_LAYER_GL_CUSTOM_TEXTURE, 0, 0);
    CHECK(!resolve_into(&damage));
    CHECK(!damage.resolve_known);
    CHECK(damage.resolve_count == 0);
}

/* The image drawer paints one quad inside its box: the list holds that box,
 * grown by the pixel a fitted picture may round outward, in 8-pixel tiles. A
 * strip of pictures under a sliding menu no longer converts the whole
 * damage (evfgrid2, 2026-12-19). */
UTEST(resolve, image_drawer_lists_its_box)
{
    check_result = utest_result;
    const struct FM_Rect want[] = {{8, 8, 56, 32}};
    struct FM_GLDamage damage = viewport();
    reset();
    image_drawer = 3;
    custom_at(3, 16, 9, 48, 31, 0, 0, WIDTH, HEIGHT, 0);
    CHECK(resolve_into(&damage));
    CHECK(lists(&damage, want, 1));
    CHECK(sound(&damage));
    image_drawer = 0;
}

/* The scissor is the GL bound of a custom draw: the list stays inside it. */
UTEST(resolve, image_drawer_stays_in_its_scissor)
{
    check_result = utest_result;
    const struct FM_Rect want[] = {{24, 8, 40, 32}};
    struct FM_GLDamage damage = viewport();
    reset();
    image_drawer = 3;
    custom_at(3, 16, 9, 48, 31, 24, 0, 40, HEIGHT, 0);
    CHECK(resolve_into(&damage));
    CHECK(lists(&damage, want, 1));
    CHECK(sound(&damage));
    image_drawer = 0;
}

/* A split filter (the edge effect) cuts the quad itself: only the scissor
 * bounds what it paints. */
UTEST(resolve, split_image_lists_its_scissor)
{
    check_result = utest_result;
    const struct FM_Rect want[] = {{8, 16, 64, 48}};
    struct FM_GLDamage damage = viewport();
    reset();
    image_drawer = 3;
    custom_at(3, 16, 17, 48, 31, 8, 16, 64, 48, 1);
    CHECK(resolve_into(&damage));
    CHECK(lists(&damage, want, 1));
    CHECK(sound(&damage));
    image_drawer = 0;
}

/* An opaque panel over the picture leaves nothing of it to convert, and the
 * damage still clips the list beside it. */
UTEST(resolve, opaque_panel_hides_an_image)
{
    check_result = utest_result;
    const struct FM_Rect want[] = {{40, 8, 56, 32}};
    struct FM_GLDamage damage = viewport();
    reset();
    image_drawer = 3;
    custom_at(3, 16, 9, 48, 31, 0, 0, WIDTH, HEIGHT, 0);
    quad_at(0, 0, 40, HEIGHT, PAINT(255, 0x40, 0x60, 0x80), 0, 1, 1);
    CHECK(resolve_into(&damage));
    CHECK(lists(&damage, want, 1));
    CHECK(sound(&damage));
    image_drawer = 0;
}

/* Another custom drawer (filters, effects) may paint anywhere: unknown. */
UTEST(resolve, other_custom_drawer_is_unknown)
{
    check_result = utest_result;
    struct FM_GLDamage damage = viewport();
    reset();
    image_drawer = 3;
    custom_at(4, 16, 9, 48, 31, 0, 0, WIDTH, HEIGHT, 0);
    CHECK(!resolve_into(&damage));
    CHECK(!damage.resolve_known);
    image_drawer = 0;
}

UTEST_MAIN()
