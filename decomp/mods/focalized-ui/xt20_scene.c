#include "xpp/xpp_focal_body.h"
#include "fm_hook.h"

extern void xt20_graphics_redraw_vglib_call(void);
extern void xt20_display_mode_vglib_call(void);
extern void xt20_ui_scene_vglib_call(void);
extern __attribute__((long_call)) int vglib_submit_scene(
    const volatile unsigned char *output, unsigned int slot, FM_XppFocalMenuReply done);

static int xt20_menu_submit(const volatile unsigned char *output,
                            unsigned int slot, FM_XppFocalMenuReply done)
{
    return FM_XppFocal_handleMenuSubmit(output, slot, done, vglib_submit_scene);
}

static int xt20_entry_redraw(const volatile unsigned char *output,
                             unsigned int slot, FM_XppFocalRedrawReply done)
{
    return FM_XppFocal_handleEntryRedraw(output, slot, done,
                                        (FM_XppFocalRedrawSubmit)vglib_submit_scene);
}

FM_HOOK_BL_SITE_AFTER(xt20_graphics_redraw_vglib_load, xt20_graphics_redraw_vglib_call, xt20_entry_redraw);
FM_HOOK_BL_SITE(xt20_display_mode_vglib_call, xt20_entry_redraw);
FM_HOOK_BL_SITE(xt20_ui_scene_vglib_call, xt20_menu_submit);
