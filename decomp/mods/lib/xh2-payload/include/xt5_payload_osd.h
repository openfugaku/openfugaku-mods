#ifndef XT5_PAYLOAD_OSD_H
#define XT5_PAYLOAD_OSD_H
/* X-T5 4.31 card loader: an OSD painter for payloads, an extension of the xh2_payload_services
 * the loader passes to start (xh2_payload.h; BlancRyuuzaki's loader and payload ABI).
 *
 * The loader already takes stock's install of each finished OSD plane (osd_convert_install+0x140,
 * 0x147912c, bl osd_install_plane: its late hook xh2_loader_install_osd). With this extension it
 * calls the payload's painter there, after the stock converter has encoded the plane and before
 * the plane is installed, so a payload can draw over (or under) what stock drew. The next frame
 * starts again from stock's own pixels; nothing a painter writes persists. This is the method
 * Fuji Xcape ran on the camera for FRAMING GUIDELINE, moved into the loader's hook so the
 * site keeps one owner.
 *
 * A payload finds the extension through the size field:
 *     const struct xt5_payload_services *x = xt5_payload_osd_services(services);
 *     if (x) x->set_osd_painter(my_painter);
 * Loaders without it (every X-H2 build) pass base.size == sizeof(struct xh2_payload_services).
 *
 * Plane (X-T5 4.31, proven on a camera by Fuji Xcape): size points at u16
 * {width, height} (rear LCD 960 x 640; EVF and HDMI planes are larger); rows at run-length rows
 * with a stride of align16(width) * 4 bytes; lengths at one u16 byte count per row. A row is
 * 5-byte runs (alpha, blue, green, red, length minus one) that cover exactly width pixels. Stock
 * leaves a fully transparent row EMPTY (length 0): a painter that only edits complete rows skips
 * nearly every row (the foundation branch's first X-T5 run drew nothing for this reason). The plane
 * memory is not cacheable; read and write it with aligned 64-bit accesses.
 *
 * THE PAINTER RUNS ON STOCK'S DISPLAY TASK, not on UI task 1 where start, event and idle run. A
 * painter:
 *   - may read and write this call's rows (within one stride per row) and lengths, read stock
 *     RAM, and use the payload's own memory (statics; its stack use should stay small, the display
 *     task's stack size is unknown);
 *   - must not call any loader service (they are UI-task only), any stock function, or anything
 *     that blocks, waits, allocates or takes a lock;
 *   - must return within a small fraction of a frame (it delays this plane's install);
 *   - must expect concurrent UI-task code: share state with event/idle through single aligned
 *     words or its own sequence counters.
 * It is called for every plane stock installs (layer 0 on the rear screen; others for the EVF and
 * HDMI) while the payload does not hold the overlay through show; it filters by its own rules
 * (for example REC mode and no menu open). */
#include "xh2_payload.h"

#define XT5_PAYLOAD_OSD_VERSION 1u

typedef void (*xt5_payload_osd_painter)(unsigned int layer, const unsigned short *size,
                                        unsigned char *rows, unsigned short *lengths);

struct xt5_payload_services {
    struct xh2_payload_services base;  /* base.size == sizeof(struct xt5_payload_services) */
    unsigned int osd_version, reserved;
    /* UI task only. Sets the painter; 0 removes it. A display-task call already in flight may
     * still finish with the previous painter. When the payload finishes, the loader removes the
     * painter and keeps the payload's memory until no paint call is in flight. Returns 0. */
    int (*set_osd_painter)(xt5_payload_osd_painter painter);
};

static inline const struct xt5_payload_services *
xt5_payload_osd_services(const struct xh2_payload_services *services)
{
    const struct xt5_payload_services *x = (const struct xt5_payload_services *)services;
    if (!services || services->size < sizeof(struct xt5_payload_services) ||
        x->osd_version != XT5_PAYLOAD_OSD_VERSION || !x->set_osd_painter)
        return 0;
    return x;
}
#endif
