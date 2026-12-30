/* Target-independent crop, straighten, rotate and mirror of the RAW editor. */
#ifndef FM_FOCAL_EDITOR_CROP_H
#define FM_FOCAL_EDITOR_CROP_H

#include <stdint.h>

enum FM_EditorAspect {
    FM_ED_ASPECT_3_2 = 0,
    FM_ED_ASPECT_4_3,
    FM_ED_ASPECT_1_1,
    FM_ED_ASPECT_16_9,
    FM_ED_ASPECT_5_4,
    FM_ED_ASPECT_65_24,
    FM_ED_ASPECT_COUNT,
};

enum { FM_ED_ZOOM_MIN = 100, FM_ED_ZOOM_MAX = 400, FM_ED_PAN_MAX = 100,
       FM_ED_ANGLE_MAX = 30 };         /* half-degrees */

/* The picture is mirrored, straightened, cropped and turned, in this order: the crop and the pan
 * are those of the mirrored picture before its quarter turns. */
struct FM_EditorCrop {
    uint16_t zoom;                  /* percent, FM_ED_ZOOM_MIN..FM_ED_ZOOM_MAX */
    uint8_t aspect;                 /* enum FM_EditorAspect */
    uint8_t turn;                   /* quarter turns clockwise, 0..3 */
    uint8_t mirror;
    int8_t angle;                   /* half-degrees, clockwise */
    int8_t pan_x, pan_y;            /* -100..+100 of the room around the crop */
};

struct FM_EditorCropRect {
    int x, y, w, h;
};

void FM_EditorCrop_reset(struct FM_EditorCrop *c);
int FM_EditorCrop_equal(const struct FM_EditorCrop *a, const struct FM_EditorCrop *b);
/* The crop inside a width x height picture. A straightened picture is cropped inside the largest
 * rectangle without empty corners. */
void FM_EditorCrop_rect(const struct FM_EditorCrop *c, int width, int height,
                        struct FM_EditorCropRect *out);
/* The same rectangle on the picture turned clockwise by `turn` quarters (height x width after an odd turn). */
void FM_EditorCrop_turnedRect(const struct FM_EditorCrop *c, unsigned int turn, int width, int height,
                              struct FM_EditorCropRect *out);
/* A pan by dx, dy as the turned picture shows it. Returns 1 when the crop moved. */
int FM_EditorCrop_pan(struct FM_EditorCrop *c, unsigned int turn, int dx, int dy);
/* Adaptive zoom step: 2% below 150%, 5% for 150..219%, 10% at 220%+. */
int FM_EditorCrop_stepZoom(int zoom, int direction);
/* The largest rectangle of the width:height aspect inside the frame rotated by half_degrees,
 * centered: every pixel of it samples the unrotated picture. */
int FM_EditorCrop_inscribedRect(unsigned width, unsigned height, int half_degrees,
                                struct FM_EditorCropRect *out);

#endif
