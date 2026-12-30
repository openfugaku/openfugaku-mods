#ifndef XPP_VECTORS_H
#define XPP_VECTORS_H

#include "../../include/x70_vectors.h"

/* CPU raster backends fill owned atlas cells through the current GLES
 * context. Pixels include the one-texel transparent shelf border. */
int xpp_vectors_begin_page(struct x70_vectors *vectors, unsigned int page);
int xpp_vectors_upload_alpha(struct x70_vectors *vectors,
                             const struct x70_vector *entry,
                             const unsigned char *pixels,
                             unsigned int width, unsigned int height);
int xpp_vectors_upload_alpha_row(struct x70_vectors *vectors,
                                 const struct x70_vector *entry,
                                 const unsigned char *pixels,
                                 unsigned int width, unsigned int row);
int xpp_vectors_upload_rgba_row(struct x70_vectors *vectors,
                                const struct x70_vector *entry,
                                const unsigned char *pixels,
                                unsigned int width, unsigned int row);
int xpp_vectors_raster_gvff_row(const void *resource, unsigned int canvas_width,
                                unsigned int canvas_height, unsigned int origin_x,
                                unsigned int origin_y, unsigned int cell_width,
                                unsigned int cell_height, unsigned int row_index,
                                unsigned char *rgba);
int xpp_vectors_ensure_stock(struct x70_vectors *vectors, const unsigned int *ids,
                             unsigned int count, unsigned int height);
/* Rasterize stock artwork at the requested dimensions. `prepare` may
 * substitute a prepared copy and skip leading paths (0: draw them all). */
typedef int (*xpp_vectors_stock_prepare_fn)(unsigned int id, const void *resource,
    void *scratch, unsigned int capacity, const void **prepared, unsigned int *first_path);
int xpp_vectors_ensure_stock_with(struct x70_vectors *vectors,
                                  const struct x70_vector_request *requests,
                                  unsigned int count, unsigned int height,
                                  xpp_vectors_stock_prepare_fn prepare);
int xpp_vectors_ensure_stock_shadow(struct x70_vectors *vectors,
                                    const unsigned int *ids,
                                    unsigned int count, unsigned int height);
typedef int (*xpp_vectors_shadow_row_fn)(void *context, unsigned int row,
                                         unsigned char *alpha);
int xpp_vectors_render_shadow_rows(struct x70_vectors *vectors,
                                   const struct x70_vector *entry,
                                   unsigned int source_width,
                                   unsigned int source_height, float radius,
                                   xpp_vectors_shadow_row_fn read_alpha,
                                   void *context);

#endif
