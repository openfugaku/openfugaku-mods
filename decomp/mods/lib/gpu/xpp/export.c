#include "xpp_gl_session.h"

#include <limits.h>
#include <stddef.h>

enum {
    BACKING_WIDTH = 1024,
    BACKING_LAYOUT_TILED = 0xb,
    PIXEL_BYTES = 4,
    ROW_BYTES = BACKING_WIDTH * PIXEL_BYTES,
    TILE_ROWS = 8,
    COPY_UNTILE = 1,
    COPY_SYNCHRONOUS = 1,
};

struct FM_CopyCommand {
    unsigned int source, destination;
    unsigned int source_format, destination_format;
    unsigned int control;
    unsigned int source_width, source_height;
    unsigned int destination_width, destination_height;
    unsigned int length, source_pitch, destination_pitch;
    unsigned int completion;
};

_Static_assert(offsetof(struct FM_CopyCommand, control) == 0x10, "EGL copy control offset");
_Static_assert(sizeof(struct FM_CopyCommand) == 0x34, "EGL copy command size");

extern int xpp_egl_copy_engine_submit(unsigned int display, const void *command,
                                     unsigned int synchronous);

int FM_xpp_export_band(const struct xpp_gl_session *session, const struct xpp_gl_backing *backing,
    unsigned int destination, unsigned int destination_bytes,
    unsigned int view_height, unsigned int top, unsigned int bottom)
{
    if (!session || !session->active || !session->display || !backing || !backing->dmp ||
        backing->width != BACKING_WIDTH || (backing->height != 512 && backing->height != 256) ||
        backing->layout != BACKING_LAYOUT_TILED || backing->bpp != PIXEL_BYTES ||
        session->width != backing->width || session->height != backing->height ||
        !destination || ((backing->dmp | destination) & (PIXEL_BYTES - 1)) ||
        view_height > backing->height || top >= bottom || bottom > view_height ||
        ((view_height | top | bottom) & (TILE_ROWS - 1)) ||
        destination_bytes < view_height * ROW_BYTES ||
        destination > UINT_MAX - view_height * ROW_BYTES ||
        backing->dmp > UINT_MAX - backing->height * ROW_BYTES)
        return XPP_GL_SESSION_COPY;

    const unsigned int source = backing->dmp + (view_height - bottom) * ROW_BYTES;
    const unsigned int target = destination + top * ROW_BYTES;
    const unsigned int rows = bottom - top;
    if (source < target + rows * ROW_BYTES && target < source + rows * ROW_BYTES)
        return XPP_GL_SESSION_COPY;

    /* The backing starts at the GL bottom row. Mode 1 untile copies the
     * selected tile rows into ascending display rows. Match the source and
     * destination dimensions as the stock EGL producer does. */
    const struct FM_CopyCommand command = {
        .source = source,
        .destination = target,
        .control = COPY_UNTILE,
        .source_width = BACKING_WIDTH,
        .source_height = rows,
        .destination_width = BACKING_WIDTH,
        .destination_height = rows,
    };
    return xpp_egl_copy_engine_submit(session->display, &command, COPY_SYNCHRONOUS) == 1
        ? 0 : XPP_GL_SESSION_COPY;
}
