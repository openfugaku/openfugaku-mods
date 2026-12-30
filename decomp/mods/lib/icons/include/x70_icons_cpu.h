#ifndef X70_ICONS_CPU_H
#define X70_ICONS_CPU_H

/* The platform's atlas sink for the CPU icon backend. The backend rasterizes
 * the generated paths and hands each padded alpha cell to the platform; XPP
 * uploads it through GLES and the browser copies it into Wasm memory. */

#include "x70_icons.h"

int x70_icons_atlas_upload(struct x70_vectors *vectors,
                           const struct x70_vector *entry,
                           const unsigned char *pixels,
                           unsigned int width, unsigned int height);
int x70_icons_atlas_upload_row(struct x70_vectors *vectors,
                               const struct x70_vector *entry,
                               const unsigned char *pixels,
                               unsigned int width, unsigned int row);

#endif
