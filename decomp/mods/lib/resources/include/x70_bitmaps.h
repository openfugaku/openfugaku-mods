/* GVFF declarations served by the stock bitmap getters; bitmaps.md. */
#ifndef X70_BITMAPS_H
#define X70_BITMAPS_H
#include "x70_resources.h"

#define X70_BITMAP_RESOURCE_MAGIC 0x58424d52u
struct x70_bitmap_resource {
    unsigned int magic;
    unsigned short width, height;
    const unsigned char *data;       /* aligned GVFF, immutable while visible */
    unsigned int size;
    /* Optional preparation of palette colors before stock queues this
     * immutable vector. Used by the rectangle-callback compatibility API. */
    void (*prepare)(const struct x70_bitmap_resource *resource);
};
#define X70_BITMAP_RESOURCE(name) \
    const struct x70_bitmap_resource name __attribute__((used, aligned(4)))
#define X70_STOCK_BITMAP(index) (0xff000000u | (index))
/* Named stock ids retain stock catalog lookup and theme behavior. */
#define X70_STOCK_ICON_FILM_PROVIA X70_STOCK_BITMAP(0x42a)

/* Declaration ids are unique link addresses, as for text. GVFF data and
 * declaration must both be in the mod region. No init/table allocation and
 * no shared numeric catalog range. Use X70_RESOURCE_ID(my_bitmap) in rows.
 * Geometry must use the stock GVFF format (version 2/1, 56-byte header).
 * Bitmap data stays immutable while stock objects can cache it. */
const struct x70_bitmap_resource *x70_bitmap_resource(unsigned int id);
void x70_bitmap_prepare(unsigned int id);
/* Nonzero for a declaration drawn in its own literal colors (a fixed
 * rectangle recipe, X70_BITMAP_SWATCHES) rather than the palette's. */
int x70_bitmap_fixed_colors(unsigned int id);

/* Caller-owned storage: one immutable GVFF per icon, sized by declared
 * rectangle count. Plate recipes use stock's primary/secondary mappings;
 * fixed recipes keep their RGB colors (e.g. theme preview swatches). */
#define X70_BITMAP_RECT_BYTES(rectangles) (56 + 128 * (rectangles))
struct x70_bitmap_rect_icon {
    struct x70_bitmap_resource bitmap;
    const void *owner;
    int index;
    unsigned int capacity, used, ready, fixed, error;
};
struct x70_bitmap_rectangles {
    unsigned int count, rectangles;
    struct x70_bitmap_rect_icon *icons;
    unsigned char *data;
    unsigned int fixed;
};
#define X70_BITMAP_RECTANGLES(count_, rectangles_) \
    (&(struct x70_bitmap_rectangles){ (count_), (rectangles_), \
        (struct x70_bitmap_rect_icon[count_]){{0}}, \
        (unsigned char *)(unsigned int[(count_) * X70_BITMAP_RECT_BYTES(rectangles_) / 4]){0} })
#define X70_BITMAP_SWATCHES(count_, rectangles_) \
    (&(struct x70_bitmap_rectangles){ (count_), (rectangles_), \
        (struct x70_bitmap_rect_icon[count_]){{0}}, \
        (unsigned char *)(unsigned int[(count_) * X70_BITMAP_RECT_BYTES(rectangles_) / 4]){0}, 1 })
void x70_bitmap_rect_bind(struct x70_bitmap_rectangles *storage, unsigned int slot,
                         const void *owner, int index, unsigned int width, unsigned int height,
                         void (*prepare)(const struct x70_bitmap_resource *));
int x70_bitmap_rect_begin(struct x70_bitmap_rect_icon *icon, int x_origin, int y_origin);
int x70_bitmap_rect_end(void);

/* Optional decoration of an existing text id (not a new cached resource).
 * Caller owns one binding per declared row; no global allocation ceiling.
 * Register at init after row construction; keep binding alive until unload.
 * This bridges native choice records until the menu declarations expose
 * bitmap ids directly. A text resource's .icon still works without a binding. */
/* A padded stock sprite can extend beyond the 48x48 row frame so that its
 * ink matches the stock row badge. Coordinates are relative to the row;
 * extents still go through the stock bitmap getter/scaling path. */
struct x70_bitmap_row_frame { short x, y; unsigned short width, height; };
struct x70_bitmap_text_icon {
    unsigned int text_id, bitmap_id;
    int indent;
    struct x70_bitmap_text_icon *next; /* private after registration */
    const struct x70_bitmap_row_frame *row_frame; /* NULL: native 48x48 frame */
};
int x70_bitmap_text_icon_register(struct x70_bitmap_text_icon *binding);
const struct x70_bitmap_text_icon *x70_bitmap_text_icon(unsigned int text_id);
#endif
