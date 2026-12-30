/* The framing on the X100T 1.11.
 *
 * Callers paired by emulator call trace: the REC family ov48b_states33_to37_* and the
 * half-press family ov48b_state_switch_*. The X100T's other five grid caller
 * families were not reached by the traced states and keep the stock grid. */
#include "fm_exr2_framing.h"
#include "fm_hook.h"
#include "api.h"
#include "ui/panels/panel_descriptor_state_views.h"

/* The X100T wide grid body 0x01aa8bb0 draws its lines with 0xff000919 (kind
 * 5, attribute 0x12, opacity 50, as the framing's packets); its 0xff000000 is not
 * a solid block, so masks and guides drawn with it stayed invisible. */
#define GRID_FILL 0xff000919u

/* Stock visibility (X100T wide grid body 0x01aa8bb0): descriptor setting 0
 * enabled and either the descriptor gate clear or style 3. Unlike the X70 the
 * X100T has no overlay_parameterf7ec term, and ov48_ui keeps the gate byte at
 * +0x660 and the style word at +0x118 (X70 +0x674/+0x124). */
#define X100T_DESCRIPTOR_GATE 0x660
#define X100T_STYLE_ENABLED 0x118

static int guides_shown(void)
{
    const unsigned char *ui = (const unsigned char *)ov48_ui;
    return ov48_descriptor_setting_enabled(0) == 1 &&
        (!ui[X100T_DESCRIPTOR_GATE] ||
         *(const volatile int *)(ui + X100T_STYLE_ENABLED) == 3);
}

#include "fm_exr2_framing_callers.h"

FM_HOOK_CALL(ov48b_states33_to37_draw_variant3, overlay_select_geometry_rotation, 1, FM_Exr2Framing_cleanLandscape);
FM_HOOK_CALL(ov48b_states33_to37_draw_variant4, overlay_select_geometry_rotation, 1, FM_Exr2Framing_cleanPortrait);
FM_HOOK_CALL(ov48b_states33_to37_draw_variant5, overlay_select_geometry_rotation, 1, FM_Exr2Framing_cleanWide);

FM_HOOK_CALL(ov48b_states33_to37_palette_draw, update_descriptor_pair_01a3f894, 1, FM_Exr2Framing_landscape);
FM_HOOK_CALL(ov48b_state_switch_palette_draw, update_descriptor_pair_01a3f894, 1, FM_Exr2Framing_landscape);
FM_HOOK_CALL(ov48b_states33_to37_draw, update_descriptor_pair_01a40d58, 1, FM_Exr2Framing_portrait);
FM_HOOK_CALL(ov48b_state_switch_unselected_draw, update_descriptor_pair_01a40d58, 1, FM_Exr2Framing_portrait);
FM_HOOK_CALL(ov48b_states33_to37_draw_variant2, update_descriptor_pair_01a4221c, 1, FM_Exr2Framing_wide);
FM_HOOK_CALL(ov48b_state_switch_draw, update_descriptor_pair_01a4221c, 1, FM_Exr2Framing_wide);
