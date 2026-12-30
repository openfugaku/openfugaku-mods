/* XPP-only canvas-coordinate OSD images (lib/osd-image). */
#ifndef XPP_OSD_IMAGE_H
#define XPP_OSD_IMAGE_H

struct ov48b_resource_object;

enum xpp_osd_view_rotation {
    XPP_OSD_VIEW_ROTATION_0 = 0,
    XPP_OSD_VIEW_ROTATION_90 = 90,
    XPP_OSD_VIEW_ROTATION_270 = 270
};

/* Queue a kind-2 image in the active logical canvas (720x480 LCD or 640x480
 * EVF), allowing stock to scale it for the output. Supply the native painter's
 * view rotation explicitly; the overlay canvas rotation was zero in the tested
 * pass and does not identify that native rotation. Use this for the same view
 * the stock painter is rendering. This function only sets per-object rotation;
 * it does not change global rotation or flip state. Unsupported rotations and
 * invalid image/group inputs return NULL without allocating an object. */
struct ov48b_resource_object *xpp_osd_canvas_image_in_group(
    unsigned int group, int x, int y, const void *pixels, unsigned int width,
    unsigned int height, unsigned int stride, unsigned int drawn_width,
    unsigned int drawn_height, enum xpp_osd_view_rotation view_rotation);

#endif
