#include "../include/x70_icons_cpu.h"
#include "../../vectors/xpp/include/xpp_vectors.h"

int x70_icons_atlas_upload(struct x70_vectors *vectors,
                           const struct x70_vector *entry,
                           const unsigned char *pixels,
                           unsigned int width, unsigned int height)
{
    return xpp_vectors_upload_alpha(vectors, entry, pixels, width, height);
}

int x70_icons_atlas_upload_row(struct x70_vectors *vectors,
                               const struct x70_vector *entry,
                               const unsigned char *pixels,
                               unsigned int width, unsigned int row)
{
    return xpp_vectors_upload_alpha_row(vectors, entry, pixels, width, row);
}
