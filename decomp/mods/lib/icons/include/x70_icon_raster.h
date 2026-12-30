#ifndef X70_ICON_RASTER_H
#define X70_ICON_RASTER_H

/* CPU rasterization of the generated icon paths. A backend owns the scratch
 * and the output pixels; rasterization itself needs no GL context. */

#include "x70_icons.h"

#define X70_ICON_RASTER_MAX_SIZE 254u
#ifndef X70_ICON_RASTER_PATHS
#define X70_ICON_RASTER_PATHS 2u
#endif
#define X70_ICON_RASTER_SUBPATHS 48u
#define X70_ICON_RASTER_POINTS 640u

struct x70_icon_raster_point {
    double x, y;
};

struct x70_icon_raster_subpath {
    unsigned int first, count;
    unsigned char closed;
};

struct x70_icon_raster_path {
    struct x70_icon_raster_point points[X70_ICON_RASTER_POINTS];
    struct x70_icon_raster_subpath subpaths[X70_ICON_RASTER_SUBPATHS];
    unsigned int point_count, subpath_count;
};

struct x70_icon_raster_crossing {
    float x;
    int winding;
};

struct x70_icon_raster {
    struct x70_icon_raster_path paths[X70_ICON_RASTER_PATHS];
    struct x70_icon_raster_crossing crossings[X70_ICON_RASTER_POINTS];
    unsigned char mask[X70_ICON_RASTER_MAX_SIZE + 2u];
    unsigned char coverage[X70_ICON_RASTER_MAX_SIZE + 2u];
};

/* Rasterize `icon` into `pixels`, which holds (width + 2) * (height + 2)
 * alpha bytes. The cell includes a one-pixel transparent border. `outline`
 * widens strokes in 1/16 of the SVG's 24-unit viewBox. Zero on success. */
int x70_icon_rasterize(struct x70_icon_raster *raster,
                       const struct x70_icon_definition *icon,
                       unsigned int width, unsigned int height,
                       unsigned int outline, unsigned char *pixels);

#endif
