/* Stock's overlay geometry transform (ov48b_transform_geometry). Most EXR II
 * bodies take the overlay's missing-component flags first; the X20 and
 * X100S take only the four pointers and transform every component. The
 * MENU_CALLBACK_ICONS locator records which ABI the body's stock uses. */
#ifndef FM_OVERLAY_GEOMETRY_H
#define FM_OVERLAY_GEOMETRY_H

#include "api.h"
#include "x70mod_target.h"

#ifndef X70MOD_MENU_CALLBACK_ICONS_TRANSFORM_FLAGS
#error "MENU_CALLBACK_ICONS layout lacks TRANSFORM_FLAGS; rerun its locator for this body"
#endif

#if !X70MOD_MENU_CALLBACK_ICONS_TRANSFORM_FLAGS
/* Declared under its own type: GCC 4.6 compiles a call through a cast to an
 * incompatible function type into an abort. */
void fm_overlay_transform_four_pointers(float *x, float *y, unsigned short *width, unsigned short *height)
    __asm__("ov48b_transform_geometry");
#endif

static inline void fm_overlay_transform_geometry(int flags, float *x, float *y,
                                                 unsigned short *width, unsigned short *height)
{
#if X70MOD_MENU_CALLBACK_ICONS_TRANSFORM_FLAGS
    ov48b_transform_geometry(flags, x, y, width, height);
#else
    (void)flags;
    fm_overlay_transform_four_pointers(x, y, width, height);
#endif
}

#endif
