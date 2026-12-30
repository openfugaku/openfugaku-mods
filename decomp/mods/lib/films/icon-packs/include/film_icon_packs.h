/* FILM ICONS packs: alternate artwork for every film-simulation icon.
 *
 * Pack 0 is STOCK (the films' own resources, unchanged). Packs 1..
 * FILM_ICON_PACKS are built from compact geometry (icon_packs.generated.c,
 * from lib/films/film_icon_packs.py) into camera GVFF blobs on the heap, once per
 * pack, the first time it is selected. Resource ids never change: the stock
 * bitmap data getter (lib/resources bitmaps.c) asks x70_bitmap_data_alias()
 * for every id, and the selected pack answers the film icon ids with its own
 * blobs. Stock's drawn-object cache keys on the data pointer, so the next
 * draw of every surface uses the selected pack. README.md. */
#ifndef FILM_ICON_PACKS_H
#define FILM_ICON_PACKS_H

#include "film_icon_packs.generated.h"
#ifdef XPP_TARGET
/* X100F 2.12 templates: MONOCHROME picker 0x54a and Q 0x4de, the same container and ink
 * record layout as the X70's (header 56, three paints, background to 256; ink record at
 * 256 / 440), checked at run time by film_icon_pack_check_template. */
#undef FILM_ICON_PACK_TEMPLATE_PICKER
#undef FILM_ICON_PACK_TEMPLATE_Q
#define FILM_ICON_PACK_TEMPLATE_PICKER 0xff00054au
#define FILM_ICON_PACK_TEMPLATE_Q 0xff0004deu
/* MONOCHROME's I.Q. row value strip (150x42), the picker layout: value strips' container. */
#define FILM_ICON_PACK_TEMPLATE_VALUE 0xff000549u
/* xpp/icons_x100f.c: cut Neutral's and LEICA X's STOCK art (ui task, once). */
void film_icon_stock_art(void);
extern int film_icon_stock_art_status;
/* The I.Q. row value strip ids (150x42, word 1 of the I.Q. picker rows), 0 if none. */
extern const unsigned int film_icon_pack_value_ids[FILM_ICON_PACK_SLUGS];
/* Heap held by built packs that are not drawn, and its free (ui task, no menu open). */
unsigned int film_icon_pack_spare_bytes(void);
void film_icon_pack_release(void);
#endif

#define FILM_ICON_PACK_STOCK 0u
/* film_icon_pack_select refusals: no such pack; the stock templates are not
 * the expected GVFF layout; the heap refused the pack's blobs. */
#define FILM_ICON_PACK_INVALID (-22)
#define FILM_ICON_PACK_TEMPLATE (-5)
#define FILM_ICON_PACK_NO_MEMORY (-12)

/* One film's artwork: offsets into its pack's shape bytes and points, and
 * the integer refit of the picker artwork into the Q cell. */
struct film_icon_pack_icon {
    unsigned short shape, point, scale;
    int dx, dy;
};
struct film_icon_pack {
    const unsigned char *shapes;  /* per icon: paths, then per path rings and per ring points */
    const short *points;          /* x, y pairs in 1/FILM_ICON_PACK_POINT units, y down */
    unsigned int bytes;           /* all of the pack's blobs, each FILM_ICON_PACK_ALIGN-aligned */
    struct film_icon_pack_icon icons[FILM_ICON_PACK_SLUGS];
};
extern const struct film_icon_pack film_icon_packs[FILM_ICON_PACKS];
/* Resource ids (picker, Q) in slug order; lib/films generate.py. */
extern const unsigned int film_icon_pack_ids[FILM_ICON_PACK_SLUGS][2];

/* Restyled STOCK artwork (M family, PN + H/S), answered when no pack is
 * selected: resource id and GVFF blob, ended by {0, 0}; generate.py. */
struct film_stock_icon { unsigned int id; const unsigned char *blob; };
extern const struct film_stock_icon film_stock_icons[];

/* Select a pack (0 STOCK). Builds its blobs on first use. 0, or a refusal
 * above (the current pack stays). Any task; the switch is one word. */
int film_icon_pack_select(unsigned int pack);
unsigned int film_icon_pack_current(void);
/* The heap bytes held by built packs, and the last refusal (0 none). */
extern unsigned int film_icon_pack_heap_bytes;
extern int film_icon_pack_status;

/* Loaded card-film monograms use stable resource ids per film slot. Updating
 * a name publishes new immutable picker/Q blobs; old blobs stay alive because
 * stock's drawn-object cache may still hold their addresses. */
#define FILM_ICON_MONOGRAM_SLOTS 16u
#define FILM_ICON_MONOGRAM_GENERATIONS 32u
#define FILM_ICON_MONOGRAM_LIMIT (-28)
unsigned int film_icon_monogram_id(unsigned int slot, unsigned int style);
int film_icon_monogram_update(unsigned int slot, const char *letters);
/* Last monogram update result: 0 success, or the refusal from the update API. */
extern int film_icon_monogram_status;
extern const unsigned short film_monogram_offsets[27];
extern const unsigned char film_monogram_data[];
/* Picker art for the editor, pinned to TILES regardless of the user's pack. */
unsigned int film_icon_editor_art(unsigned int picker);
/* Focal preparation: 1 handled, 0 unrelated id, -1 invalid input. */
int film_icon_editor_prepare_vector(unsigned int id, const void *resource,
                                   void *scratch, unsigned int capacity,
                                   const void **prepared);

/* Bitmap data for a resource id, or 0 to keep stock's (lib/resources). */
const unsigned short *x70_bitmap_data_alias(unsigned int id);

/* Host-testable pieces of the builder. size: the blob's byte count. build:
 * writes one blob (style 0 picker, 1 Q) from the stock template blob of
 * that style and returns its size. check: 0 when a stock template blob has
 * the layout the builder copies (film_icon_packs.py check_templates). */
unsigned int film_icon_pack_blob_size(const struct film_icon_pack *pack, unsigned int slug);
unsigned int film_icon_pack_build(unsigned char *out, const struct film_icon_pack *pack,
                                  unsigned int slug, unsigned int style, const unsigned char *template_blob);
int film_icon_pack_check_template(const unsigned char *template_blob, unsigned int style);

#endif
