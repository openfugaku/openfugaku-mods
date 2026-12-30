/* Built-in film icons from shared geometry (film_icon_geometry.py): the
 * generated tables in film_tables.c and the builder in film_icon_build.c. */
#ifndef FILM_ICON_GEOMETRY_H
#define FILM_ICON_GEOMETRY_H

#define FILM_ICON_STYLES 2u
#define FILM_ICON_HEADER_WORDS 14u
#define FILM_ICON_PAINT_WORDS 27u
#define FILM_ICON_PATHS 2u
#define FILM_ICON_PATH_FIXED_WORDS 11u

/* One icon: its zero-filled GVFF storage, header style (0 picker, 1 Q), the
 * ring counts of its plate and canister paths and where their ring indices
 * start in its group's lists. */
struct film_icon_plan {
    unsigned char *blob;
    unsigned char style, plate, ink;
    unsigned short list;
};

/* Icons that share rings: each distinct ring is its point count, then x and
 * y of every point in half units, at points + rings[i]. */
struct film_icon_group {
    const unsigned char *points;
    const unsigned short *rings;
    const unsigned char *lists;
    const struct film_icon_plan *plans;
    unsigned int count;
};

/* The release's artwork check reads both from the linked image (film_icon_geometry.py's linked_icons). */
_Static_assert(sizeof(struct film_icon_plan) == sizeof(void *) + 8
               && __builtin_offsetof(struct film_icon_plan, list) == sizeof(void *) + 4, "film icon plan layout");
_Static_assert(__builtin_offsetof(struct film_icon_group, count) == 4 * sizeof(void *), "film icon group layout");

extern const unsigned int film_icon_headers[FILM_ICON_STYLES][FILM_ICON_HEADER_WORDS];
extern const unsigned int film_icon_paints[FILM_ICON_PAINT_WORDS];
extern const unsigned int film_icon_path_words[FILM_ICON_PATHS][FILM_ICON_PATH_FIXED_WORDS];
/* The catalog's added-film icons (lib/films) and the restyled stock icons
 * STOCK answers (film_stock_icons, lib/films/icon-packs). */
extern const struct film_icon_group film_icon_group_catalog, film_icon_group_stock;

/* Writes every icon of a group (FM_BootSettings, before stock draws one). */
void film_icon_build(const struct film_icon_group *group);

#endif
