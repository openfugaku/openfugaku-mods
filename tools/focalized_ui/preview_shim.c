/* Host preview: the root component PREVIEW_ROOT laid out through the toolkit
 * into a layer tree, settled, and batched by layer-gl as the camera's
 * renderer batches it. preview.py rasterizes the batch. */
#include "focal_layer_gl.h"
#include "focal_effects_filters.h"
#include "focal_software_renderer.h"
#include "focal_software_effects.h"
#include "focal_ui.h"
#include "focal_components.h"
#include "focal_assets.h"
#include "fm_focal_host_renderer.h"
#include "fm_focal_host_limits.h"
#include "stock_artwork_paints_x70_110.h"
#include "x70_vectors.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef PREVIEW_DYNAMIC_ROOT
static void (*preview_root)(const void *props);
void preview_set_root(void (*root)(const void *props)) { preview_root = root; }
#define PREVIEW_ROOT preview_root
#else
extern void PREVIEW_ROOT(const void *props);
#endif

#define PREVIEW_LAYERS 128u
/* Frames run until motion and placement settle, at most this long. */
#define PREVIEW_FRAME_MS 16u
#define PREVIEW_SETTLE_MS 4000u
/* The renderer's theme tracking (focalized-ui theme.c). */

static struct Focal_DLItem preview_items[FM_FOCAL_ITEMS];
static char preview_text[FM_FOCAL_TEXT_BYTES];
static struct Focal_Layer preview_tree_layers[PREVIEW_LAYERS];
static struct Focal_DLSpan *preview_compact[PREVIEW_LAYERS];
static struct Focal_LayerMemo preview_roots[PREVIEW_LAYERS];
static struct Focal_Owner preview_owners[PREVIEW_LAYERS];
static unsigned char preview_clay[4u * 1024u * 1024u] __attribute__((aligned(8)));
static struct Focal_DLArena preview_arena;
static struct Focal_LayerTree preview_tree;
static struct Focal_UI *preview_ui;
static void *preview_ui_storage;
static struct Focal_LayerGL preview_batch;

/* Previews draw no camera bitmaps: an image keeps its frame and stays empty. */
int Focal_LayerGL_imageDrawer(void) { return 0; }

int Focal_LayerGL_setImage(unsigned int slot, const struct Focal_LayerGLImage *image)
{
    (void)slot;
    (void)image;
    return -1;
}

void gles_bind_buffer(unsigned int target, unsigned int buffer)
{
    (void)target;
    (void)buffer;
}

void gles_enable(unsigned int capability) { (void)capability; }
void gles_disable(unsigned int capability) { (void)capability; }
void gles_enable_client_state(unsigned int state) { (void)state; }
void gles_disable_client_state(unsigned int state) { (void)state; }

void gles_vertex_pointer(int size, unsigned int type, int stride, const void *pointer)
{
    (void)size;
    (void)type;
    (void)stride;
    (void)pointer;
}

void gles_color_pointer(int size, unsigned int type, int stride, const void *pointer)
{
    (void)size;
    (void)type;
    (void)stride;
    (void)pointer;
}

void gles_draw_elements(unsigned int mode, int count, unsigned int type, const void *indices)
{
    (void)mode;
    (void)count;
    (void)type;
    (void)indices;
}

void gles_color4_float(float red, float green, float blue, float alpha)
{
    (void)red;
    (void)green;
    (void)blue;
    (void)alpha;
}

void gles_draw_arrays(unsigned int mode, int first, int count)
{
    (void)mode;
    (void)first;
    (void)count;
}

/* The native preview has no stock icon artwork: every code point comes from
 * the font. Mach-O links no undefined weak symbol, so the host defines it. */
int x70_glyphs_artwork(unsigned int code, unsigned int size,
                       struct x70_glyph_bitmap **glyph)
{
    (void)code;
    (void)size;
    (void)glyph;
    return 0;
}
static struct x70_glyphs preview_glyph_cache;
static struct Focal_LayoutAssets preview_assets;
static struct Focal_Collector preview_collector;
static struct x70_vectors preview_vector_cache;
static unsigned char preview_vector_pages[X70_VECTORS_PAGES]
    [X70_VECTORS_ARTWORK_PAGE * X70_VECTORS_ARTWORK_PAGE * 4];
static struct { unsigned int id, height, width; } preview_vector_sizes[X70_VECTORS_MAX];
static unsigned int preview_vector_size_count;

/* The preview draws vectors from preview_vector_pages, seeded by preview.py;
 * nothing renders them on the host. */
int x70_vectors_measure(unsigned int id, unsigned int height, unsigned int *width_out)
{
    unsigned int i;
    if (!width_out || !height) return -1;
    for (i = 0; i < preview_vector_size_count; ++i)
        if (preview_vector_sizes[i].id == id && preview_vector_sizes[i].height == height) {
            *width_out = preview_vector_sizes[i].width;
            return 0;
        }
    return -1;
}

int x70_vectors_render_with(struct x70_vectors *vectors,
                            const struct x70_vector *entries,
                            unsigned int count,
                            int (*draw)(const struct x70_vector *,
                                        unsigned int, unsigned int))
{
    (void)vectors; (void)entries; (void)count; (void)draw;
    return -1;
}

int x70_vectors_stock_draw(const struct x70_vector *entries,
                           unsigned int count, unsigned int page)
{
    (void)entries; (void)count; (void)page;
    return -1;
}

/* Host previews seed vector pixels, so there are no ink bounds. */
int x70_vectors_ink_bounds(unsigned int id, unsigned int height,
                           unsigned int canvas_width, unsigned int canvas_height,
                           unsigned int *left, unsigned int *top,
                           unsigned int *right, unsigned int *bottom)
{
    (void)id; (void)height; (void)canvas_width; (void)canvas_height;
    (void)left; (void)top; (void)right; (void)bottom;
    return -1;
}

int x70_vectors_render_shadow_with(struct x70_vectors *vectors,
    const struct x70_vector *entries, unsigned int count, x70_vectors_draw_fn draw)
{ return -1; } /* Host previews seed the reference silhouette pixels directly. */

void x70_vectors_render_destroy(struct x70_vectors *vectors) { (void)vectors; }

/* Previews render vectors when drawn; nothing to plan ahead. */
void FM_FocalRenderer_planVector(unsigned int id, unsigned int size) { (void)id; (void)size; }

int FM_FocalRenderer_glyphBounds(unsigned int code, unsigned int size,
                              int *left, unsigned int *width)
{
    const struct x70_glyph *glyph;
    unsigned int x, y, first, end = 0;
    if (!x70_glyphs_read_begin(&preview_glyph_cache)) return 0;
    glyph = x70_glyphs_find(&preview_glyph_cache, code, size);
    first = glyph ? glyph->w : 0;
    for (y = 0; glyph && y < glyph->h; ++y) {
        const unsigned char *row = preview_glyph_cache.pages[glyph->page] +
            (glyph->y + y) * X70_GLYPHS_PAGE + glyph->x;
        for (x = 0; x < glyph->w; ++x) if (row[x]) {
            if (x < first) first = x;
            if (x + 1u > end) end = x + 1u;
        }
    }
    if (glyph) *left = glyph->left + (int)first;
    x70_glyphs_read_end(&preview_glyph_cache);
    if (end <= first) return 0;
    *width = end - first;
    return 1;
}

void preview_glyphs_init(void)
{
    x70_glyphs_init(&preview_glyph_cache, X70_STOCK_FONT_TRACKING);
}

int preview_glyphs_insert(unsigned int code, unsigned int size,
                          unsigned int width, unsigned int height,
                          int left, int top, unsigned int advance,
                          const unsigned char *alpha)
{
    if (advance > 255u) return -1;
    return x70_glyphs_insert(&preview_glyph_cache, code, size, alpha,
                             width, height, left, top, advance * X70_GLYPH_SUBPIXEL);
}

void preview_vectors_init(void)
{
    x70_vectors_init(&preview_vector_cache, X70_VECTORS_ARTWORK_PAGE, X70_VECTORS_RGBA8);
    memset(preview_vector_pages, 0, sizeof preview_vector_pages);
    preview_vector_size_count = 0;
}

int preview_vectors_insert(unsigned int id, unsigned int height, unsigned int paint_set,
                           unsigned int width, const unsigned char *rgba)
{
    struct x70_vector entry = {0};
    unsigned int page = preview_vector_cache.page;
    unsigned int x = preview_vector_cache.shelf_x;
    unsigned int y = preview_vector_cache.shelf_y;
    unsigned int row_height = preview_vector_cache.shelf_height;
    unsigned int cell_width = width + 2, cell_height = height + 2;
    unsigned int i, j;
    if (!id || !height || height > X70_VECTORS_MAX_SIZE || !width || width > X70_VECTORS_MAX_SIZE || !rgba ||
        preview_vector_cache.count >= X70_VECTORS_MAX) return -1;
    if (x70_vectors_find_painted(&preview_vector_cache, id, height, 0, paint_set)) return 0;
    if (x + cell_width > X70_VECTORS_ARTWORK_PAGE) {
        x = 0;
        y += row_height;
        row_height = 0;
    }
    if (y + cell_height > X70_VECTORS_ARTWORK_PAGE) {
        ++page;
        x = 0;
        y = 0;
        row_height = 0;
    }
    if (page >= X70_VECTORS_PAGES || y + cell_height > X70_VECTORS_ARTWORK_PAGE)
        return -1;
    entry.id = id;
    entry.height = (unsigned short)height;
    entry.page = (unsigned char)page;
    entry.paint_set = (unsigned char)paint_set;
    entry.x = (unsigned short)(x + 1);
    entry.y = (unsigned short)(y + 1);
    entry.w = (unsigned short)width;
    entry.h = (unsigned short)height;
    for (j = 0; j < height; ++j) {
        unsigned int destination = ((unsigned int)entry.y + j) * X70_VECTORS_ARTWORK_PAGE + entry.x;
        memcpy(&preview_vector_pages[page][destination * 4], &rgba[j * width * 4], width * 4);
    }
    preview_vector_cache.entries[preview_vector_cache.count++] = entry;
    preview_vector_cache.shelf_x = x + cell_width;
    preview_vector_cache.shelf_y = y;
    preview_vector_cache.shelf_height = row_height > cell_height ? row_height : cell_height;
    preview_vector_cache.page = page;
    if (preview_vector_size_count < X70_VECTORS_MAX) {
        preview_vector_sizes[preview_vector_size_count].id = id;
        preview_vector_sizes[preview_vector_size_count].height = height;
        preview_vector_sizes[preview_vector_size_count].width = width;
        ++preview_vector_size_count;
    }
    return 0;
}

static void *preview_allocate(unsigned int bytes) { return malloc(bytes); }

/* Draw and present each pass at once, as the camera's renderer reports it,
 * so motion that waits for its first frame on screen runs. */
static void present(uint32_t now)
{
    const struct Focal_FramePass *pass = Focal_captureFrame(preview_ui);
    if (!pass) return;
    Focal_frameDrawn(preview_ui, pass->sequence);
    Focal_framePresented(preview_ui, now);
}

static void preview_themed_root(const void *props)
{
    FOCAL_THEME(&Focal_Theme_x100vi) { PREVIEW_ROOT(props); }
}

/* Lay out PREVIEW_ROOT in a fresh tree, run frames until it settles, and
 * batch the tree. 0, or -1 when the toolkit cannot start or batching runs
 * out of capacity. */
/* Name what the camera's toolkit could not lay out. */
static int layout_failed(void)
{
    static const char *const LAYOUT[] = {
        "none", "Clay element or text capacity", "display-list arena",
        "layer table or pass layers", "misuse", "memo props arena",
    };
    const char *name = Focal_errorName(preview_ui);
    const int layout = Focal_layoutError(preview_ui);
    fprintf(stderr, "Focal layout error: %s; layer layout: %s\n", name ? name : "unnamed",
            layout >= 0 && layout < (int)(sizeof LAYOUT / sizeof LAYOUT[0]) ? LAYOUT[layout] :
                                                                              "unknown");
    return -3;
}

int preview_layout(int width, int height)
{
    struct Focal_LayerLayoutHooks hooks = {
        .measure = Focal_Collector_measureText,
        .measure_context = &preview_collector,
        .collect = Focal_Collector_item,
        .collect_context = &preview_collector,
    };
    uint16_t root;
    uint32_t now = 0;
    memset(&preview_assets, 0, sizeof preview_assets);
    Focal_Collector_begin(&preview_collector, &preview_glyph_cache, &preview_assets, 0);
    /* The previous preview's records go back before its tree is replaced. */
    if (preview_ui) Focal_reset(preview_ui);
    Focal_DLArena_init(&preview_arena, preview_items, FM_FOCAL_ITEMS,
                      preview_text, FM_FOCAL_TEXT_BYTES);
    Focal_LayerTree_init(&preview_tree, preview_tree_layers, PREVIEW_LAYERS,
                        &preview_arena, preview_compact);
    root = Focal_Layer_add(&preview_tree, FOCAL_LAYER_NONE, 1u, FOCAL_LAYER_OPAQUE);
    Focal_Layer_setFrame(&preview_tree, root, 0.0f, 0.0f, (float)width, (float)height);
    if (Focal_LayerLayout_memorySize(FM_FOCAL_ELEMENTS) > sizeof preview_clay ||
        !(preview_ui_storage || (preview_ui_storage = calloc(1, Focal_storageSize()))) ||
        !(preview_ui = Focal_create(preview_ui_storage, Focal_storageSize())) ||
        Focal_init(preview_ui, &preview_tree, preview_owners, preview_clay,
                    FM_FOCAL_ELEMENTS, preview_roots, &hooks))
        return -1;
    Focal_setAllocator(preview_ui, preview_allocate, free);
    if (Focal_Software_registerEffects()) return -1;
    /* A pass the camera's toolkit cannot lay out fails here too. */
    (void)Focal_frame(preview_ui, preview_themed_root, 0, 1u, now);
    if (Focal_error(preview_ui)) return layout_failed();
    present(now);
    while ((Focal_pending(preview_ui) || Focal_Presentation_waiting(preview_ui)) &&
           now < PREVIEW_SETTLE_MS) {
        now += PREVIEW_FRAME_MS;
        (void)Focal_frame(preview_ui, preview_themed_root, 0, 1u, now);
        if (Focal_error(preview_ui)) return layout_failed();
        present(now);
    }
    /* Focal_frame has released the Clay context; the next preview_layout
     * initializes a fresh one, so no measurement cache needs resetting. */
    if (preview_collector.overflow) return -2;
    Focal_LayerGL_releaseStorage(&preview_batch);
    Focal_LayerGL_init(&preview_batch);
    Focal_LayerGL_setAllocator(&preview_batch, preview_allocate, free);
    return Focal_LayerGL_build(&preview_batch, &preview_tree, width, height,
                              &preview_glyph_cache, &(struct x70_vector_atlases){{&preview_vector_cache, 0}});
}

int preview_has_glyph(unsigned int code, unsigned int size)
{
    return x70_glyphs_find(&preview_glyph_cache, code, size) != 0;
}

int preview_has_vector(unsigned int id, unsigned int height, unsigned int paint_set)
{
    return x70_vectors_find_painted(&preview_vector_cache, id, height, 0, paint_set) != 0;
}

/* Shadow and outline facts for preview.py's artwork rasterizer; the
 * toolkit's own symbols stay private to the library. */
unsigned int preview_shadow_source(unsigned int id) { return x70_vectors_shadow_source(id); }
float preview_shadow_radius(unsigned int id) { return x70_vectors_shadow_radius(id); }
unsigned int preview_shadow_padding(unsigned int id) { return x70_vectors_shadow_padding(id); }
/* Declared here, not through x70_icons.h: a test compiles this shim with
 * PREVIEW_ROOT naming an icons function. */
unsigned int x70_icons_outline_source(unsigned int id);
unsigned int x70_icons_outline_width(unsigned int id);
unsigned int preview_outline_source(unsigned int id) { return x70_icons_outline_source(id); }
unsigned int preview_outline_width(unsigned int id) { return x70_icons_outline_width(id); }

unsigned int preview_glyph_request_count(void) { return preview_assets.glyph_count; }
unsigned int preview_glyph_request_code(unsigned int i) { return preview_assets.glyphs[i].id; }
unsigned int preview_glyph_request_size(unsigned int i) { return preview_assets.glyphs[i].size; }
unsigned int preview_vector_request_count(void) { return preview_assets.vector_count; }
unsigned int preview_vector_request_id(unsigned int i) { return preview_assets.vectors[i].id; }
unsigned int preview_vector_request_size(unsigned int i) { return preview_assets.vectors[i].size; }
unsigned int preview_vector_request_paint_set(unsigned int i)
{ return preview_assets.vectors[i].paint_set; }

/* The camera's stock preparation for a place's colors: a request's paint set
 * wins; stock artwork's own place supplies one otherwise. */
int preview_vector_prepare(unsigned int id, unsigned int paint_set, const void *resource,
                           void *scratch, unsigned int capacity, const void **prepared)
{
    const struct x70_vector_paints *paints = paint_set ?
        x70_vectors_paint_set_colors(paint_set) :
        Focalized_stockPlacePaints(Focalized_stockPlace(id));
    return paints ? x70_vectors_prepare_paints(resource, scratch, capacity, prepared, paints)
                  : -1;
}

/* Layout tests query the visible geometry and paint in scalar form. */
typedef void (*PreviewInspectQuad)(int kind, int x0, int y0, int x1, int y1,
                                   int texel_width, int texel_height,
                                   unsigned int r, unsigned int g,
                                   unsigned int b, unsigned int a);
void preview_inspect_quads(PreviewInspectQuad inspect)
{
    for (unsigned int i = 0; i < preview_batch.span_count; ++i) {
        const struct Focal_LayerGLSpan *span = &preview_batch.spans[i];
        if (span->texture == FOCAL_LAYER_GL_CUSTOM_TEXTURE) continue;
        int kind = !span->texture ? 0 : span->texture < FOCAL_LAYER_GL_VECTOR_TEXTURE ? 1 : 2;
        for (unsigned int q = span->first; q < (unsigned int)span->first + span->count; ++q) {
            const struct Focal_LayerGLVertex *v = &preview_batch.vertices[q * 4u];
            inspect(kind, v[0].x, v[0].y, v[2].x, v[2].y, v[2].u - v[0].u, v[2].v - v[0].v,
                    v[0].rgba[0], v[0].rgba[1], v[0].rgba[2], v[0].rgba[3]);
        }
    }
}

static const unsigned char *preview_vector_pixels(const struct x70_vectors *cache,
                                                  unsigned int page)
{
    return cache == &preview_vector_cache ? preview_vector_pages[page] : 0;
}

int preview_rasterize(unsigned char *pixels, int width, int height)
{
    const struct x70_vector_atlases vectors = {{&preview_vector_cache, 0}};
    return Focal_Software_draw(&preview_batch, &preview_glyph_cache, &vectors,
                               preview_vector_pixels, pixels, width, height, 0);
}

void preview_scale_rgba(const unsigned char *source, unsigned char *output,
                        int width, int height, int scale)
{
    int x, y, sx, sy;
    size_t scaled_width = (size_t)width * scale;
    for (y = 0; y < height; ++y) {
        unsigned char *row = output + (size_t)y * scale * scaled_width * 4u;
        for (x = 0; x < width; ++x)
            for (sx = 0; sx < scale; ++sx)
                memcpy(row + ((size_t)x * scale + sx) * 4u,
                       source + ((size_t)y * width + x) * 4u, 4);
        for (sy = 1; sy < scale; ++sy)
            memcpy(row + (size_t)sy * scaled_width * 4u, row, scaled_width * 4u);
    }
}
