#include "xpp_gl_session.h"
#include "fm_rgba_tiles.h"

extern const unsigned int xpp_texture_tiled_4x4_lookup[16];

static FM_TileSurface surface(const struct xpp_gl_backing *backing)
{
    return (FM_TileSurface){backing->cpu, backing->width, backing->height,
                            backing->bpp, backing->layout};
}

void FM_xpp_resolve_alpha(const struct xpp_gl_backing *backing, unsigned int view_height,
                          unsigned int left, unsigned int top, unsigned int right, unsigned int bottom)
{
    if (!backing) return;
    FM_TileSurface pixels = surface(backing);
    FM_Tiles_resolve(&pixels, view_height, left, top, right, bottom);
}

int xpp_gl_backing_copy_rgba(const struct xpp_gl_backing *backing,
    unsigned int x, unsigned int y, unsigned int width, unsigned int height,
    unsigned char *dst, unsigned int dst_stride)
{
    if (!backing) return XPP_GL_SESSION_COPY;
    FM_TileSurface pixels = surface(backing);
    return FM_Tiles_copy(xpp_texture_tiled_4x4_lookup, &pixels, x, y, width, height,
                         dst, dst_stride) ? XPP_GL_SESSION_COPY : 0;
}
