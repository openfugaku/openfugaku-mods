/* In-place three-shear rotation of a packed 8-bit 4:2:2 plane.
 *
 * The plane is 2 bytes per pixel: each pair of pixels is {Y0, Y1, Cb, Cr}
 * (4 bytes), rows are pitch_bytes apart. A positive angle rotates the
 * picture clockwise as viewed (a horizontal line gains dy/dx = tan(angle)
 * in row coordinates); the angle is in half-degrees. Samples taken from
 * outside the plane are filled with the nearest edge pixel, so the frame
 * corners are smeared edge color, never empty. Angles clamp to the
 * editor's +/-15 degrees. (The largest same-aspect rectangle inside the
 * rotated frame lives with the editor's crop geometry.) */
#ifndef FM_PLANE_ROTATE_H
#define FM_PLANE_ROTATE_H

#include <stddef.h>

/* Scratch the rotation needs: six row-shear sample arrays (luma, Cb and Cr
 * before and after shifting: 2*(width + 2*ceil(width/2)) bytes) or the column
 * shear's 128-column by 128-row tile and per-column parameters, whichever is
 * larger; for 6000x4000 (pitch 12000) that is 24000 bytes. */
size_t FM_PlaneRotate_scratchBytes(unsigned width, unsigned pitch_bytes, unsigned height);

/* Optional progress callback, invoked periodically during the rotation
 * (every 128 rows of a row shear, and before every column tile, which holds
 * at most 128 byte columns) so a long rotation can let other tasks run.
 * May be NULL. */
typedef void (*FM_PlaneRotateYield)(void *context);

/* Rotates plane in place. Angle 0 (and any invalid argument, including too
 * small scratch) leaves the plane untouched. */
void FM_PlaneRotate_rotate422(unsigned char *plane, unsigned width, unsigned height,
                              unsigned pitch_bytes, int angle_half_degrees,
                              void *scratch, size_t scratch_bytes,
                              FM_PlaneRotateYield yield, void *yield_context);

enum {
    FM_PLANE_MIRROR_LEFT_RIGHT = 0, /* flip columns; each pair's Y0/Y1 swap */
    FM_PLANE_MIRROR_UP_DOWN = 1,    /* flip row order; bytes stay in place */
};

/* Mirrors the packed plane in place about the chosen axis. Refuses (returns 0
 * and leaves the plane untouched) NULL plane, zero or odd width/height, a
 * pitch smaller than 2*width or not a multiple of 4, an unaligned plane and
 * an unknown axis. Returns 1 when mirrored. The yield callback runs every
 * 128 processed rows, like the rotation's. */
int FM_PlaneRotate_mirror422(unsigned char *plane, unsigned width, unsigned height,
                             unsigned pitch_bytes, int axis,
                             FM_PlaneRotateYield yield, void *yield_context);

#endif
