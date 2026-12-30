#ifndef X70_GLYPHS_H
#define X70_GLYPHS_H

struct ov48b_text_configuration;

/* The font engine's configuration, captured through its option object and
 * restored through ov48b_configure_font. Capture fails (-1) without a
 * handle or when an option read fails. */
int x70_glyphs_capture_configuration(struct ov48b_text_configuration *configuration);
int x70_glyphs_restore_configuration(const struct ov48b_text_configuration *configuration);

#define X70_GLYPHS_PAGE 256
#define X70_GLYPHS_PAGES 8
#define X70_GLYPHS_MAX 512
#define X70_GLYPHS_INK 32
#define X70_GLYPH_SUBPIXEL 8

/* Every page holds glyphs the latest frame drew: the screen needs more than
 * the atlas. Invalid input and stock rasterization failures remain -1. */
#define X70_GLYPHS_FULL (-2)
/* A reader holds the atlas, or the only page left to fill is still drawn by
 * a frame in flight. Try again after the next x70_glyphs_frame_end. */
#define X70_GLYPHS_BUSY (-3)

/* A glyph size: the cell height in pixels, and in bits 8..15 a narrower
 * cell width for condensed text (stock's catalog scale_x, a fitted label);
 * 0 there is a square cell. Every glyph `size` below is one of these. */
#define X70_GLYPH_SIZE(height, width) ((unsigned int)(height) | \
    ((unsigned int)(width) < (unsigned int)(height) ? (unsigned int)(width) << 8 : 0u))
#define X70_GLYPH_HEIGHT(size) ((size) & 0xffu)
#define X70_GLYPH_WIDTH(size) (((size) >> 8) & 0xffu ? ((size) >> 8) & 0xffu : (size) & 0xffu)
/* Registered raster-font styles are opt-in; ordinary stock glyph sizes stay unchanged. */
#define X70_GLYPH_STYLE(size) ((size) >> 16)
#define X70_FONT_RASTER_STYLE(index) (3u | ((unsigned int)(index) << 3))
#define X70_FONT_IS_RASTER_STYLE(font) (((font) & 3u) == 3u)

/* A text's font (Clay fontId, a display list text item's `a`): its weight
 * in bits 0..1, X70_FONT_FIT, and in bits 3..7 how far its cells are
 * condensed, in 32nds of its size. A fitting text condenses further to
 * stay inside the clip it is laid out in (Focal_LayerLayout). */
#define X70_FONT_WEIGHT(font) ((font) & 3u)
#define X70_FONT_FIT 4u
#define X70_FONT_CONDENSE_MAX 31u
#define X70_FONT_CONDENSE(font) (((font) >> 3) & X70_FONT_CONDENSE_MAX)
#define X70_FONT_CONDENSED(font, condense) (((font) & 7u) | (unsigned int)(condense) << 3)
/* The condensing of a text drawn at `percent` of its width. */
#define X70_FONT_CONDENSE_PERCENT(percent) \
    ((percent) && (percent) < 100u ? ((100u - (percent)) * 32u + 50u) / 100u : 0u)

/* The glyph size of `font` at pixel size `size`. */
static inline unsigned int x70_glyphs_font_size(unsigned int font, unsigned int size)
{
    if (X70_FONT_IS_RASTER_STYLE(font)) return size | (((font >> 3) + 1u) << 16);
    unsigned int condense = X70_FONT_CONDENSE(font);
    return condense ? X70_GLYPH_SIZE(size, size - (size * condense + 16u) / 32u) : size;
}

/* XPP fits text by scaling the native-height cell. Animated clips can
 * change the fitted width each frame, so the atlas key must stay stable. */
static inline unsigned int x70_glyphs_atlas_size(unsigned int size)
{
#if defined(XPP_TARGET) || defined(FOCAL_WEB_XPP)
    return X70_GLYPH_HEIGHT(size);
#else
    return size;
#endif
}

struct x70_glyph {
    unsigned int code : 21; /* Unicode scalar value. */
    unsigned int advance : 11; /* In 1/8 pixel units, at most 255 pixels. */
    unsigned int size; /* Dimensions and registered raster-font style. */
    unsigned char page, x, y, w, h;
    signed char left, top;
    unsigned char texels_per_pixel; /* 0 or 1 for native-resolution ink. */
};
/* The texels_per_pixel of the empty cell a refused glyph gets. A glyph the font has and that is
 * blank is not one: its rasterizer succeeds, with a cell of no size. */
#define X70_GLYPH_REFUSED 0xffu

enum x70_glyph_page_state {
    X70_GLYPH_PAGE_FREE,     /* no glyphs; may be filled */
    X70_GLYPH_PAGE_FILLED,   /* holds glyphs */
    X70_GLYPH_PAGE_RETIRING, /* evicted; its pixels stay until frames end */
    /* No page: the owner gave fewer than X70_GLYPHS_PAGES pages. Set after
     * initialization (x70_glyphs_init_deferred) for every index at or past
     * the owner's count; page 0 is always present. Such a page is never
     * filled, read, evicted or counted free, so its pixels are never
     * touched (x70_glyphs_init, which clears every page, is not for such an
     * owner). Eviction needs two present pages; with one, an insertion that
     * finds the page full answers X70_GLYPHS_FULL until the owner clears
     * the cache (x70_glyphs_clear_idle). */
    X70_GLYPH_PAGE_ABSENT,
};

struct x70_glyph_page {
    /* Next free shelf. Rows [0, shelf_y + shelf_height) are in use. */
    unsigned int shelf_x, shelf_y, shelf_height;
    /* frames_begun when a frame last drew from this page or a glyph was
     * inserted into it: the least recently used page is evicted first. */
    unsigned int used;
    /* RETIRING: reusable once frames_ended reaches this. */
    unsigned int reuse_after;
    unsigned int state;
};

/* One writer task (stock's font engine on UILIB) inserts; readers on other
 * tasks never wait for it. Readers hold the atlas only while they compute
 * (never across a blocking call), so the writer always finds it free when
 * it runs below them; a reader that preempts an insert sees the atlas
 * unavailable for that moment. Pages a frame in flight may still upload or
 * draw are only reused once that frame has ended. */
/* X-Processor Pro and X-Processor 4 builds keep the atlas pixels outside this struct. The cache
 * state holds atomic words and CPU-hot lookup tables, so it must stay in cached
 * memory, while the 512 KiB of pixels are write-once, GPU-read data that fit
 * stock's uncached graphics pool. The owner points `pages` at
 * X70_GLYPHS_PAGES pages of X70_GLYPHS_PAGE_BYTES before the first insertion,
 * or at fewer pages with the others marked X70_GLYPH_PAGE_ABSENT. */
#define X70_GLYPHS_PAGE_BYTES (X70_GLYPHS_PAGE * X70_GLYPHS_PAGE)
/* A camera build for AArch64 (the X-Processor 5 bodies) does the same, so a
 * cache can draw from pages baked into read-only data (lib/glyphs-baked) and
 * cost its bookkeeping only. The rule reads what the compiler states about
 * every unit, because every unit of an image that sees the struct must agree
 * on its layout: a per-library flag could leave one of them out. Hosted
 * AArch64 builds (the host checks on such a computer) keep the pages inside. */
#if !defined(X70_GLYPHS_EXTERNAL_PAGES) && \
    (defined(XPP_TARGET) || defined(XP4_TARGET) || (defined(__aarch64__) && !__STDC_HOSTED__))
#define X70_GLYPHS_EXTERNAL_PAGES 1
#endif
struct x70_glyphs {
#ifdef X70_GLYPHS_EXTERNAL_PAGES
    unsigned char (*pages)[X70_GLYPHS_PAGE_BYTES];
#else
    unsigned char pages[X70_GLYPHS_PAGES][X70_GLYPHS_PAGE_BYTES];
#endif
    struct x70_glyph glyphs[X70_GLYPHS_MAX]; /* Sorted by size, then code. */
#ifdef XP4_TARGET
    /* The columns [first, end) of the glyphs whose ink was asked for last, by code: the processor
     * reads the pages without its inner cache there. Only the task that lays out asks or inserts. */
    struct { unsigned int code, size; unsigned char known, first, end; } ink[X70_GLYPHS_INK];
#endif
    unsigned int count;
    struct x70_glyph_page page_state[X70_GLYPHS_PAGES];
    unsigned int page; /* the page being filled */
    unsigned int dirty;
    /* Half-open rectangles, including each inserted cell's padding. */
    struct { unsigned short left, top, right, bottom; } dirty_bounds[X70_GLYPHS_PAGES];
    volatile unsigned int access; /* X70_GLYPHS_WRITER | reader count */
    volatile unsigned int frames_begun, frames_ended;
    unsigned int evictions;
    int tracking; /* Font advance correction in pixels, set at initialization. */
    /* Advances whenever `glyphs` changes order or membership (an insert, an
     * eviction, initialization); never 0. A reader that kept indices into
     * `glyphs` keeps them while it is unchanged. */
    unsigned int generation;
};
#define X70_GLYPHS_WRITER 0x80000000u
/* Set by x70_glyphs_retire: no reader or writer can begin any more. */
#define X70_GLYPHS_RETIRED 0x40000000u
/* The raster scratch one glyph or copy needs. */
#define X70_GLYPHS_SCRATCH_BYTES (100u * 100u)

void x70_glyphs_init(struct x70_glyphs *g, int tracking);
/* A caller-supplied raster scratch; otherwise the raster library reserves
 * spare memory on first use. */
void x70_glyphs_setScratch(unsigned char *scratch);
/* Initialize metadata without touching page pixels. Insertion clears each
 * glyph cell before publishing it to the renderer. */
void x70_glyphs_init_deferred(struct x70_glyphs *g, int tracking);

/* Readers: 1 when the atlas may be read until x70_glyphs_read_end; 0 while
 * the writer is mid-insert (treat every glyph as missing; never wait). */
int x70_glyphs_read_begin(struct x70_glyphs *g);
void x70_glyphs_read_end(struct x70_glyphs *g);
/* The writer: 1 when no reader holds the atlas. Insertion runs between
 * write_begin and write_end on a shared atlas. */
int x70_glyphs_write_begin(struct x70_glyphs *g);
void x70_glyphs_write_end(struct x70_glyphs *g);

/* Ends the atlas's use before its pixel storage is taken away: no reader or
 * writer can begin afterwards (they see the atlas unavailable, as during an
 * insert), and 1 is returned once none is active and no frame is in flight,
 * so the owner may then free the pixels. 0 means a user is still active; the
 * atlas stays retired and the call can be repeated. Never waits. Call it from
 * a task that does not itself draw from the atlas. */
int x70_glyphs_retire(struct x70_glyphs *g);

/* The drawing task, around each frame that reads the atlas. frame_begin
 * takes the read lock (0, with nothing taken, while the writer is
 * mid-insert); release it with read_end once the batch is built. The
 * frame's pages keep their pixels until frame_end, after upload and draw. */
int x70_glyphs_frame_begin(struct x70_glyphs *g);
void x70_glyphs_frame_end(struct x70_glyphs *g);
/* Under the read lock, after building a frame: the pages (bit per page) its quads draw from. */
void x70_glyphs_mark_pages(struct x70_glyphs *g, unsigned int pages);
/* Drop cached cells for a new working set once uploads have finished.
 * Returns 1 when the cache was cleared, or 0 while readers still own it. */
int x70_glyphs_clear_idle(struct x70_glyphs *g);

const struct x70_glyph *x70_glyphs_find(const struct x70_glyphs *g,
                                         unsigned int code, unsigned int size);
/* Horizontal coverage in the glyph's cell. Holds the atlas read lock during
 * the measurement and returns zero if no ink is available yet. */
int x70_glyphs_ink_bounds(struct x70_glyphs *glyphs, unsigned int code, unsigned int size,
                          int *left, unsigned int *width);
/* Fills the current page, then a free or reusable page. Once no page is
 * free, the least recently used page (not used by the latest frame) is
 * evicted so that it is reusable by the time the current page fills. */
int x70_glyphs_insert(struct x70_glyphs *g, unsigned int code, unsigned int size,
                      const unsigned char *alpha, unsigned int w, unsigned int h,
                      int left, int top, unsigned int advance);
/* Pages that hold no glyphs. Starting to fill the last one evicts the least
 * recently used page, so inserts that fit while two remain evict nothing. */
unsigned int x70_glyphs_free_pages(const struct x70_glyphs *g);

/* One rasterized cell for x70_glyphs_ensure to publish. A zero width or
 * height has no ink and `alpha` may be 0. `left` and `top` are the cell's
 * position from the pen's baseline origin in the atlas cell. */
struct x70_glyph_bitmap {
    unsigned int width, height;
    int left, top;
    unsigned int advance; /* In 1/8 pixel units. */
    /* Writable coverage storage owned by the backend, `width * height`
     * bytes. Zero width or height ignores it. */
    unsigned char *alpha;
    unsigned char texels_per_pixel;
};

/* A target's font rasterizer. The shared x70_glyphs_ensure walks the text,
 * skips cached glyphs and publishes each bitmap. A backend supplies only the
 * font-specific steps: prepare a batch, rasterize one code point, and finish
 * or abandon the batch. One backend instance is selected at link time. */
struct x70_glyph_rasterizer {
    unsigned int font_styles; /* Backend accepts registered raster-font style keys. */
    /* On the serialized font owner: capture the current configuration and
     * prepare to rasterize `utf8` at `size`. `context` is private to the
     * backend. 0, or an error that ensure returns without rasterizing. */
    int (*begin)(const char *utf8, unsigned int length, unsigned int size,
                 void **context);
    /* Rasterize one code point and set `*glyph` to its output cell.
     * `context` is the pointer begin produced. */
    int (*rasterize)(unsigned int code, unsigned int size,
                     struct x70_glyph_bitmap **glyph, void *context);
    /* Restore the font after the batch. Runs after a failed rasterize too. */
    int (*end)(void *context);
};
/* Optional target artwork: a code point that stands for stock icon artwork rather than a font
 * glyph. Called by x70_glyphs_ensure before the font rasterizer, on the same serialized task.
 * 0 when `code` is not artwork, 1 with `*glyph` set to its cell (as the rasterizer's), -1 when
 * the artwork cannot be drawn. A build that defines no such function draws every code point
 * from the font. */
int x70_glyphs_artwork(unsigned int code, unsigned int size,
                       struct x70_glyph_bitmap **glyph) __attribute__((weak));

/* Return the target's rasterizer, or 0 when the build has no font backend
 * (measurement and cache hits still work). */
const struct x70_glyph_rasterizer *x70_glyphs_rasterizer(void);

/* UILIB only: the stock font engine shares mutable rasterization state.
 * Takes the write lock around each insertion. */
int x70_glyphs_ensure(struct x70_glyphs *g, const char *utf8,
                      unsigned int length, unsigned int size);
/* x70_glyphs_ensure for text the next frame waits for: a cache with nothing left
 * to evict is emptied and filled again with what is asked for. It does so only
 * while *cleared is 0, and sets it; the owner zeroes it once a frame has drawn
 * whole, so a screen larger than the cache is not rasterized without end. */
int x70_glyphs_ensure_clearing(struct x70_glyphs *g, const char *utf8, unsigned int length,
                               unsigned int size, unsigned int *cleared);
/* x70_glyphs_ensure for text a frame waits for: a glyph the rasterizer
 * refuses (-1) becomes an empty cell without ink or advance, and the rest of
 * the text is still rasterized. Adds the refusals to `*refused` and sets
 * `*code` to the last one. X70_GLYPHS_BUSY and X70_GLYPHS_FULL are returned
 * as ensure returns them. With `cleared`, a full cache is emptied for the text
 * as x70_glyphs_ensure_clearing does; 0 never empties it.
 * Readers find the empty cell, so no frame waits for the glyph; this call and
 * x70_glyphs_ensure ask the font for it again, and count it only once. */
int x70_glyphs_ensure_or_empty(struct x70_glyphs *g, const char *utf8,
                               unsigned int length, unsigned int size,
                               unsigned int *refused, unsigned int *code,
                               unsigned int *cleared);
/* The writer: how many glyphs in the cache the font refused. Copies up to `max` of them to `out`,
 * from the `from`th on. */
struct x70_glyph_want;
unsigned int x70_glyphs_refused(const struct x70_glyphs *g, unsigned int from,
                                struct x70_glyph_want *out, unsigned int max);
unsigned int x70_utf8_next(const char **text, const char *end);
/* Writes code as UTF-8 plus a NUL into out (5 bytes); returns the byte count, 0 if code is not a Unicode scalar. */
unsigned int x70_utf8_encode(char *out, unsigned int code);
/* The stock font's own spacing between glyphs, in pixels. A glyph cache keeps
 * its font's correction in `tracking`; a text's letter spacing adds to it.
 * Measuring and drawing both start from it. */
#define X70_STOCK_FONT_TRACKING (-2)
/* Advances and tracking below use 1/8 pixel units. The estimated and fitted
 * advances round the cell to a whole pixel before tracking is added. */
static inline int FM_Glyph_advance(const struct x70_glyph *glyph, int tracking)
{
    return glyph->advance ? (int)glyph->advance + tracking : 0;
}

static inline int FM_Glyph_estimatedAdvance(unsigned int size, int tracking)
{
    return (int)((X70_GLYPH_WIDTH(size) + 1u) / 2u) * X70_GLYPH_SUBPIXEL + tracking;
}
/* A fitted cell can use the resident glyph's horizontal metrics until
 * rasterization finishes. */
static inline int FM_Glyph_scaledAdvance(const struct x70_glyph *glyph, unsigned int size,
                                         int tracking)
{
    const unsigned int width = X70_GLYPH_WIDTH(glyph->size);
    if (!width || !glyph->advance) return 0;
    unsigned int pixels = (glyph->advance * X70_GLYPH_WIDTH(size) +
                           width / 2u * X70_GLYPH_SUBPIXEL) /
                          (width * X70_GLYPH_SUBPIXEL);
    return (int)pixels * X70_GLYPH_SUBPIXEL + tracking;
}
/* Letter spacing belongs to the text and adds to the cache's font correction. */
int x70_glyphs_advance(const struct x70_glyphs *g, const struct x70_glyph *glyph,
                       int letter_spacing);
/* A missing glyph or out-of-range width returns -1 pixel in subpixel units. */
int x70_glyphs_measure(const struct x70_glyphs *g, const char *utf8,
                       unsigned int length, unsigned int size, int letter_spacing);

/* Glyphs one task found missing, for the rasterizing task: one producer
 * and one consumer per list, lock-free. */
#define X70_GLYPH_WANTS 128u /* a power of two */
struct x70_glyph_want {
    unsigned int code, size;
};
struct x70_glyph_wants {
    struct x70_glyph_want entries[X70_GLYPH_WANTS];
    volatile unsigned int head; /* written by the producer */
    volatile unsigned int tail; /* written by the consumer */
    unsigned int dropped;       /* adds refused while full */
};
/* Producer: queue a glyph unless it is already queued. 0, or -1 when full
 * (counted in dropped). */
int x70_glyph_wants_add(struct x70_glyph_wants *w, unsigned int code,
                        unsigned int size);
/* Consumer: 1 with the oldest entry removed into *out, 0 when empty. */
int x70_glyph_wants_take(struct x70_glyph_wants *w, struct x70_glyph_want *out);
int x70_glyph_wants_pending(const struct x70_glyph_wants *w);

#endif
