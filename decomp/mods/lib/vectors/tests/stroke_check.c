/* The XPP stroke rasterizer walks each segment over only the columns its
 * bounds can touch. The cell bytes must not change, so this fixture's rows are
 * pinned to the bytes the column-first scan produced.
 *
 * A standalone host check (no utest): exit 0 when both heights hash to the
 * pinned values, 1 otherwise. Build with -DSTROKE_GENERATE to print them. */
#include "x70_vectors.h"
#include "xpp_vectors.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define STROKE_GOLDEN_24 0x862e44fcu
#define STROKE_GOLDEN_36 0x7f333de3u

/* One 80x48 artwork: two solid paints and a stroked, filled polyline with
 * two subpaths (one open, one closed) so both coverage passes run. */
static uint32_t fixture[1024];
static unsigned int fixture_bytes;

static unsigned int make_fixture(unsigned int repeated_edges)
{
    uint32_t *paint, *path;
    memset(fixture, 0, sizeof fixture);
    fixture[0] = 0x46465647u;
    fixture[4] = 56;               /* header bytes at +0x10 */
    fixture[5] = 1;                /* paths */
    fixture[6] = 2;                /* paints */
    fixture[7] = 0;                /* ramps */
    ((float *)fixture)[10] = 0.0f; /* min x */
    ((float *)fixture)[11] = 0.0f; /* min y */
    ((float *)fixture)[12] = 80.0f;
    ((float *)fixture)[13] = 48.0f;
    paint = fixture + 14;
    paint[1] = 0x1b00u;
    ((float *)paint)[2] = 1.0f;
    ((float *)paint)[3] = 0.0f;
    ((float *)paint)[4] = 0.0f;
    ((float *)paint)[5] = 1.0f;
    paint += 9;
    paint[1] = 0x1b00u;
    ((float *)paint)[2] = 0.0f;
    ((float *)paint)[3] = 0.0f;
    ((float *)paint)[4] = 0.0f;
    ((float *)paint)[5] = 1.0f;
    path = fixture + 14 + 2 * 9;   /* +56 +72 = byte 128 */
    path[0] = 3;                   /* stroke and fill */
    path[3] = 1;                   /* stroke paint */
    path[4] = 0;                   /* fill paint */
    path[5] = 0x29au;              /* dash */
    path[6] = 0x1900u;             /* non-zero fill */
    path[7] = 0x1801u;
    path[8] = 0x1801u;
    ((float *)path)[9] = 1.5f;     /* stroke width */
    ((float *)path)[10] = 4.0f;
    path[11] = 11 + repeated_edges;
    path[12] = (10u + repeated_edges) * 8u;
    unsigned int segment_bytes = (path[11] & ~3u) + 4u;
    {
        unsigned char *segments = (unsigned char *)(path + 13);
        float *points = (float *)(segments + segment_bytes);
        segments[0] = 2;           /* move */
        segments[1] = 4;           /* line */
        segments[2] = 4;
        segments[3] = 0;           /* close */
        segments[4] = 2;           /* move, second subpath */
        segments[5] = 4;
        segments[6] = 4;
        segments[7] = 4;
        segments[8] = 4;
        segments[9] = 4;
        segments[10] = 4;
        points[0] = 8.0f;  points[1] = 6.0f;
        points[2] = 72.0f; points[3] = 10.0f;
        points[4] = 40.0f; points[5] = 42.0f;
        points[6] = 12.0f; points[7] = 40.0f;
        points[8] = 20.0f; points[9] = 12.0f;
        points[10] = 30.0f; points[11] = 36.0f;
        points[12] = 50.0f; points[13] = 8.0f;
        points[14] = 66.0f; points[15] = 40.0f;
        points[16] = 14.0f; points[17] = 24.0f;
        points[18] = 70.0f; points[19] = 30.0f;
        /* Retrace the existing final edge in alternating directions. Each
         * pair preserves the fill and the stroke coverage of the short path. */
        for (unsigned int i = 0; i < repeated_edges; ++i) {
            unsigned int point = 16u + (i % 2u) * 2u;
            segments[11u + i] = 4;
            points[20u + i * 2u] = points[point];
            points[21u + i * 2u] = points[point + 1u];
        }
    }
    fixture_bytes = 128 + 52 + segment_bytes + path[12];
    return fixture_bytes;
}

unsigned short icon_width(unsigned int id) { (void)id; return 80; }
unsigned short icon_height(unsigned int id) { (void)id; return 48; }
unsigned int icon_kind(unsigned int id) { (void)id; return 1; }
const void *icon_data(unsigned int id) { (void)id; return fixture; }

unsigned int gles_get_current_error(void) { return 0; }
void gles_get_integer(unsigned int parameter, int *value) { (void)parameter; if (value) *value = 0; }
void gles_gen_textures(int count, unsigned int *textures) { (void)count; if (textures) *textures = 1; }
void gles_delete_textures(int count, const unsigned int *textures) { (void)count; (void)textures; }
void gles_bind_texture(unsigned int target, unsigned int texture) { (void)target; (void)texture; }
void gles_tex_parameter_integer_scalar(unsigned int target, unsigned int parameter, int value)
{ (void)target; (void)parameter; (void)value; }
void gles_tex_image2d(unsigned int target, int level, int internal_format, int width,
                      int height, int border, unsigned int format, unsigned int type,
                      const void *pixels)
{ (void)target; (void)level; (void)internal_format; (void)width; (void)height; (void)border;
  (void)format; (void)type; (void)pixels; }
void gles_tex_sub_image2d(unsigned int target, int level, int x, int y, int width,
                          int height, unsigned int format, unsigned int type,
                          const void *pixels)
{ (void)target; (void)level; (void)x; (void)y; (void)width; (void)height; (void)format;
  (void)type; (void)pixels; }
void gles_pixel_store(unsigned int parameter, unsigned int value) { (void)parameter; (void)value; }
int x70_vectors_stock_draw(const struct x70_vector *entries, unsigned int count, unsigned int page)
{ (void)entries; (void)count; (void)page; return 0; }

static unsigned int raster(unsigned int height)
{
    static unsigned char rgba[X70_VECTORS_ARTWORK_PAGE * 4u];
    unsigned int width = 0, left, top, right, bottom, row, hash = 2166136261u;
    unsigned int cell_w, cell_h;
    if (x70_vectors_measure(0xff000000u, height, &width) || !width) return 0;
    if (x70_vectors_ink_bounds(0xff000000u, height, width, height,
                               &left, &top, &right, &bottom)) {
        left = top = 0;
        right = width;
        bottom = height;
    }
    cell_w = right - left;
    cell_h = bottom - top;
    for (row = 0; row < cell_h + 2u; ++row) {
        unsigned int i;
        if (xpp_vectors_raster_gvff_row(fixture, width, height, left, top,
                                        cell_w, cell_h, row, rgba))
            return 0;
        for (i = 0; i < (cell_w + 2u) * 4u; ++i) {
            hash ^= rgba[i];
            hash *= 16777619u;
        }
    }
    return hash;
}

/* The menu's task measures an icon between two rows of another task's drawing.
 * The rows come from the tables read when the drawing began, so painting less
 * in the resource shows whether the measurement replaced them. */
static int measuring_leaves_a_drawing_alone(void)
{
    static unsigned char expected[82u * 4u], drawn[82u * 4u];
    unsigned int left, top, right, bottom;
    uint32_t *const flags = fixture + 14 + 2 * 9;
    make_fixture(0);
    if (xpp_vectors_raster_gvff_row(fixture, 80, 48, 0, 0, 80, 48, 20, expected) ||
        xpp_vectors_raster_gvff_row(fixture, 80, 48, 0, 0, 80, 48, 19, drawn)) return 0;
    *flags = 1;
    if (x70_vectors_ink_bounds(1, 48, 80, 48, &left, &top, &right, &bottom) ||
        xpp_vectors_raster_gvff_row(fixture, 80, 48, 0, 0, 80, 48, 20, drawn)) return 0;
    return !memcmp(expected, drawn, sizeof drawn);
}

int main(void)
{
    if (!measuring_leaves_a_drawing_alone()) {
        fprintf(stderr, "measuring an icon changed a drawing in progress\n");
        return 1;
    }
    unsigned int h24, h36;
    if (!make_fixture(0)) return 2;
    h24 = raster(24);
    h36 = raster(36);
#ifdef STROKE_GENERATE
    printf("%08x %08x\n", h24, h36);
    return 0;
#else
    if (h24 != STROKE_GOLDEN_24 || h36 != STROKE_GOLDEN_36) {
        fprintf(stderr, "stroke scan changed: %08x %08x expected %08x %08x\n",
                h24, h36, STROKE_GOLDEN_24, STROKE_GOLDEN_36);
        return 1;
    }
    if (!make_fixture(300) || raster(24) != h24 || raster(36) != h36) {
        fprintf(stderr, "long stroke changed coverage\n");
        return 1;
    }
    return 0;
#endif
}
