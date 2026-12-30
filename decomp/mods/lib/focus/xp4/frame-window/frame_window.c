/* The AF/MF point stays inside the added ratio's crop on the X-T3 5.11 and the X-Pro3
 * 2.00, whose routines are the X-T3's (targets/xpro3-200-xp4.json symbol_evidence) with other
 * property numbers (the target header). Addresses below are the X-T3's.
 *
 * The point is a pair of signed bytes (input_af_x, input_af_y: bAfAreaX/Y 0x1840c6c/d), counted in
 * AF grid points from the center, and the MF focus-check position is the same pair. Stock bounds it
 * to the grid af_grid_size answers for the aspect (0x10202a4 hands eAspect to the AF library 0x115f548, whose grid for
 * a stock 3:2 frame is 13 x 9, for 16:9 13 x 7 and for 1:1 9 x 9), through two readers only: the
 * mover 0x102c15c (direction keys, the touch screen, recentering) and the validity check
 * 0x1ced488; 0x10203f0 clamps the point by the grid minus half the area size, so zones and tracking
 * stay inside too. An added ratio keeps the camera's own aspect at 3:2 (the JPEG is
 * cropped), so stock bounds it to the whole 3:2 frame.
 *
 * af_grid_size runs stock, then, at a native 3:2 in stills, shrinks the grid it returns to the
 * ratio's crop (grid.h). It is in the AF library's own axes, which are the
 * sensor's: the added ratios crop the sensor image whatever the orientation.
 *
 * On a ratio change the point may lie outside the new bound: FM_Focus_keepPointInFrame runs stock's
 * clamp (0x102c4bc: the mover with code 0x30 and no movement, then the two setters), saves a moved
 * point as the stock move handler (0x1cc0368) does, and runs the stock AF refresh a size change
 * runs (0x102f620). Face and eye detection, WIDE (no point) and movie are left to stock. */
#include "x70mod.h"
#include "fm_hook.h"
#include "../../include/fm_focus_frame_window.h"
#include "grid.h"

/* Target symbols: INPUT eAspect (1 3:2), eRecordMode (XP4_RECORD_MODE_MOVIE in movie), eFocusMode,
 * bAfAreaX/Y, the UI mode (3 REC); stock routines described in the target's symbol evidence. */
extern volatile unsigned char input_aspect, input_record_mode, input_focus_mode, ui_mode;
extern volatile signed char input_af_x, input_af_y;
extern void af_point_clamp_refresh(void);
extern void af_area_refresh(unsigned int mode);
extern void focus_size_class_lookup(unsigned int focus_mode, unsigned char *first, unsigned char *second);
extern unsigned int af_size_slot(unsigned int second);
extern int af_point_property(unsigned int property);
extern void af_point_store(int property, unsigned int slot, int value);

/* AF/MF point x and y properties; the X-T3's unless the target header names others. */
#ifndef XP4_AF_POINT_PROPERTY_X
#define XP4_AF_POINT_PROPERTY_X 0x4a3
#define XP4_AF_POINT_PROPERTY_Y 0x4a4
#endif
#ifndef XP4_RECORD_MODE_MOVIE
#define XP4_RECORD_MODE_MOVIE 0x2cu
#endif

enum { UI_REC = 3, NATIVE_ASPECT_3_2 = 1, RECORD_MODE_MOVIE = XP4_RECORD_MODE_MOVIE,
       PROPERTY_X = XP4_AF_POINT_PROPERTY_X, PROPERTY_Y = XP4_AF_POINT_PROPERTY_Y };

void af_grid_size_hook_stock(void);

/* af_grid_size(out, &width, &height): the grid stock chooses (out +0x28/+0x2c, or +0x30/+0x34). */
int af_grid_size_hook(unsigned int *args)
{
    unsigned int *width = (unsigned int *)args[1], *height = (unsigned int *)args[2];
    FM_ENTRY_ARGS_STOCK(af_grid_size_hook, void(unsigned int, unsigned int *, unsigned int *))(args[0], width, height);
    if (input_aspect == NATIVE_ASPECT_3_2 && input_record_mode != RECORD_MODE_MOVIE)
        crop_grid(width, height, FM_PictureShape_aspect());
    return 1;
}

FM_HOOK_ENTRY_ARGS(af_grid_size, af_grid_size_hook);

void FM_Focus_keepPointInFrame(void)
{
    signed char x = input_af_x, y = input_af_y;
    unsigned char first, second;
    unsigned int slot;
    if (ui_mode != UI_REC || input_aspect != NATIVE_ASPECT_3_2 || input_record_mode == RECORD_MODE_MOVIE) return;
    af_point_clamp_refresh();
    if (input_af_x == x && input_af_y == y) return;
    focus_size_class_lookup(input_focus_mode, &first, &second);
    slot = af_size_slot(second);
    af_point_store(af_point_property(PROPERTY_X), slot, input_af_x);
    af_point_store(af_point_property(PROPERTY_Y), slot, input_af_y);
    af_area_refresh(0);
}
