#ifndef FOCAL_RUNTIME_PICTURES_ICONS_H
#define FOCAL_RUNTIME_PICTURES_ICONS_H

/* Artwork for the pictures frames provider (focal_runtime_pictures.h) from
 * the project's own icons (x70_icons.h): an app names
 * Focal_RuntimePicturesIcons_artwork in its struct
 * Focal_RuntimePicturesConfig. Each owned icon a layout draws (an icon id,
 * one turned by quarter turns, an outline of one) is rasterized once per
 * height by lib/icons' rasterizer into one alpha atlas page, on the UI
 * task in the layout that first draws it. Nothing of stock's is read: a
 * stock vector id has no cell and draws nothing, and so does a blurred
 * silhouette, an icon taller than FOCAL_RUNTIME_PICTURES_ICONS_HEIGHT, and
 * any icon once the page or the cell table is full.
 *
 * The page (128 by 128), the rasterizer's scratch and one cell are static:
 * about 50 KiB of zeroed data in an image that links this. */

#include <stdint.h>
#include "focal_runtime_pictures.h"

enum {
    /* The tallest icon that gets a cell. */
    FOCAL_RUNTIME_PICTURES_ICONS_HEIGHT = 62,
};

extern const struct Focal_RuntimePicturesArtwork Focal_RuntimePicturesIcons_artwork;

/* For checks and emulator runs: cells filled; requests refused because the
 * id is not an owned icon, because it is too tall or the rasterizer
 * refused it, and because the page or the table is full; the page's rows
 * in use; and requests for a blurred silhouette, which has no cell. A
 * request counts in every layout that makes it. */
struct Focal_RuntimePicturesIconsState {
    uint32_t cells, foreign, refused, full, rows, shadows;
};
extern struct Focal_RuntimePicturesIconsState Focal_RuntimePicturesIcons_state;

#endif
