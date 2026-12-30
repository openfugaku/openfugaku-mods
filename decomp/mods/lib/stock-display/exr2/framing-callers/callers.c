/* The framing on the X70 family: every stock caller of the three grid bodies, the callers of the
 * screens without information, and stock's own test for showing a guide. */
#include "fm_exr2_framing.h"
#include "fm_hook.h"
#include "api.h"
#include "ui/panels/panel_descriptor_state_views.h"

/* The 20x24 solid block the X70-family grid is drawn with. */
#define GRID_FILL 0xff000000u

static int guides_shown(void)
{
    return ov48_descriptor_setting_enabled(0) == 1 &&
        (!ov48_ui->descriptor_gate || overlay_parameterf7ec() == 1 ||
         ov48_ui->style_enabled == 3);
}

#include "fm_exr2_framing_callers.h"

FM_HOOK_CALL(ov48b_states33_to37_draw_variant3, overlay_select_geometry_rotation, 1, FM_Exr2Framing_cleanLandscape);
FM_HOOK_CALL(ov48b_states33_to37_draw_variant4, overlay_select_geometry_rotation, 1, FM_Exr2Framing_cleanPortrait);
FM_HOOK_CALL(ov48b_states33_to37_draw_variant5, overlay_select_geometry_rotation, 1, FM_Exr2Framing_cleanWide);

/* Hook the callers, so mods extending the three stock grid bodies still
 * compose. */
#define LANDSCAPE(caller) FM_HOOK_CALL(caller, update_descriptor_pair_01a3f894, 1, FM_Exr2Framing_landscape)
#define PORTRAIT(caller) FM_HOOK_CALL(caller, update_descriptor_pair_01a40d58, 1, FM_Exr2Framing_portrait)
#define WIDE(caller) FM_HOOK_CALL(caller, update_descriptor_pair_01a4221c, 1, FM_Exr2Framing_wide)
LANDSCAPE(ov48_draw_option_panel_01aff014);
LANDSCAPE(ov48_draw_option_panel_01aff690);
LANDSCAPE(ov48b_state31_palette_draw);
LANDSCAPE(ov48b_state31_variants_draw);
LANDSCAPE(ov48b_metadata_draw_variant5);
LANDSCAPE(ov48b_states33_to37_palette_draw);
LANDSCAPE(ov48b_context_variants_draw_variant2);
LANDSCAPE(ov48b_state_switch_draw_variant2);
LANDSCAPE(ov48b_state_switch_palette_draw);
LANDSCAPE(ov48b_state18_draw_variant2);
LANDSCAPE(ov48b_state18_draw_variant4);
LANDSCAPE(ov48b_state18_variants_draw_variant6);
PORTRAIT(ov48_draw_option_panel_01aff3c4);
PORTRAIT(ov48_draw_option_panel_01affae8);
PORTRAIT(ov48b_state31_unselected_draw);
PORTRAIT(ov48b_state31_variants_draw_variant2);
PORTRAIT(ov48b_states33_to37_draw);
PORTRAIT(ov48b_states33_to37_unselected_draw);
PORTRAIT(ov48b_context_variants_draw_variant3);
PORTRAIT(ov48b_state_switch_draw_variant3);
PORTRAIT(ov48b_state_switch_unselected_draw);
PORTRAIT(ov48b_state18_draw_variant3);
PORTRAIT(ov48b_state18_palette_draw);
PORTRAIT(ov48b_state18_variants_draw_variant7);
WIDE(ov48_draw_option_panel_01affe50);
WIDE(ov48_draw_option_panel_01b00294);
WIDE(ov48b_state31_wide_draw);
WIDE(ov48b_state31_variants_draw_variant3);
WIDE(ov48b_states33_to37_draw_variant2);
WIDE(ov48b_context_variants_draw);
WIDE(ov48b_state_switch_draw);
WIDE(ov48b_state_switch_variants_draw);
WIDE(ov48b_state_switch_variants_draw_variant2);
WIDE(ov48b_state18_variants_draw);
WIDE(ov48b_state18_variants_draw_variant2);
WIDE(ov48b_state18_variants_draw_variant8);
