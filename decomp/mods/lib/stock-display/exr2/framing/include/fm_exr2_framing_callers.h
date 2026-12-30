#ifndef FM_EXR2_FRAMING_CALLERS_H
#define FM_EXR2_FRAMING_CALLERS_H

/* The drawers a framing-callers part puts in place of stock's calls. The part includes this once,
 * after its GRID_FILL and guides_shown(). */
static struct FM_Exr2FramingGrid grid(void)
{
    return (struct FM_Exr2FramingGrid){GRID_FILL, guides_shown()};
}

#define GRID(name, stock, portrait, wide) \
void name(unsigned short first, unsigned short second) \
{ \
    const struct FM_Exr2FramingGrid own = grid(); \
    if (!FM_Exr2Framing_grid(&own, portrait, wide, first, second)) stock(first, second); \
}
GRID(FM_Exr2Framing_landscape, update_descriptor_pair_01a3f894, 0, 0)
GRID(FM_Exr2Framing_portrait, update_descriptor_pair_01a40d58, 1, 0)
GRID(FM_Exr2Framing_wide, update_descriptor_pair_01a4221c, 0, 1)

/* The screens without information omit the grid slot: the framing goes in once their rotation
 * is set. */
#define CLEAN(name, portrait, wide) \
void name(int angle) \
{ \
    const struct FM_Exr2FramingGrid own = grid(); \
    overlay_select_geometry_rotation(angle); \
    FM_Exr2Framing_clean(&own, portrait, wide); \
}
CLEAN(FM_Exr2Framing_cleanLandscape, 0, 0)
CLEAN(FM_Exr2Framing_cleanPortrait, 1, 0)
CLEAN(FM_Exr2Framing_cleanWide, 0, 1)

/* The Fn picker, and both Quick Menu passes (lib/resources/q-pass), beneath their own glass
 * and text. */
void FM_Exr2Framing_fnPicker(int width, int height)
{
    const struct FM_Exr2FramingGrid own = grid();
    overlay_set_dimensions(width, height);
    FM_Exr2Framing_picker(&own);
}
FM_HOOK_CALL(ov48_draw_option_panel_01b02214, overlay_set_dimensions, 1, FM_Exr2Framing_fnPicker);
void FM_StockDisplayFraming_beneathMenu(void)
{
    const struct FM_Exr2FramingGrid own = grid();
    FM_Exr2Framing_picker(&own);
}

#endif
