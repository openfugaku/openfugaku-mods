#include "xpp_gl_session.h"

/* The X-T20 maps the DMP pool uncached: stock's own tiled readback uses plain loads. */
void xpp_gl_session_texture_coherency(const void *texture, unsigned int bytes)
{
    (void)texture;
    (void)bytes;
}
