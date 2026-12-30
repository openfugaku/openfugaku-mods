/* Stock draws the information-off screen from a separate routine per group of
 * REC modes (ui_name_mode_record). P, S, A and M are in ../framing-callers/callers.c;
 * these are the rest: UILIB_SUB_SCR_RECMODE_SRAUTO, _BOKECONTROL, _SP,
 * _SPFIREWORKS and _MULTIEXP, each _OSDOFF. RECSTART_* uses the same routines.
 * Each sets its geometry and rotation, then draws chrome and no grid.
 * PANORAMA has no aspect ratio and no information-off screen. */
#include "fm_exr2_framing.h"
#include "fm_hook.h"
#include "api.h"

/* The 20x24 solid block the X70-family grid is drawn with. */
static const struct FM_Exr2FramingGrid grid = {0xff000000u, 0};

#define SCENE(name, portrait, wide) \
void name(int angle) \
{ \
    overlay_select_geometry_rotation(angle); \
    FM_Exr2Framing_clean(&grid, portrait, wide); \
}
SCENE(FM_Exr2Framing_sceneLandscape, 0, 0)
SCENE(FM_Exr2Framing_scenePortrait, 1, 0)
SCENE(FM_Exr2Framing_sceneWide, 0, 1)

#define CLEAN(caller, draw) FM_HOOK_CALL(caller, overlay_select_geometry_rotation, 1, draw)
CLEAN(ov48b_context2_draw, FM_Exr2Framing_sceneLandscape);
CLEAN(ov48b_context2_draw_variant2, FM_Exr2Framing_scenePortrait);
CLEAN(ov48b_context2_draw_variant3, FM_Exr2Framing_sceneWide);
CLEAN(ov48_draw_option_panel_01b00600, FM_Exr2Framing_sceneLandscape);
CLEAN(ov48_draw_option_panel_01b00808, FM_Exr2Framing_scenePortrait);
CLEAN(ov48_draw_option_panel_01b009cc, FM_Exr2Framing_sceneWide);
CLEAN(ov48b_state18_variants_draw_variant3, FM_Exr2Framing_sceneLandscape);
CLEAN(ov48b_state18_variants_draw_variant4, FM_Exr2Framing_scenePortrait);
CLEAN(ov48b_state18_variants_draw_variant5, FM_Exr2Framing_sceneWide);
CLEAN(ov48b_state31_variants_draw_variant4, FM_Exr2Framing_sceneLandscape);
CLEAN(ov48b_state31_variants_draw_variant5, FM_Exr2Framing_scenePortrait);
CLEAN(ov48b_state31_variants_draw_variant6, FM_Exr2Framing_sceneWide);
CLEAN(ov48b_state_switch_variants_draw_variant3, FM_Exr2Framing_sceneLandscape);
CLEAN(ov48b_state_switch_variants_draw_variant4, FM_Exr2Framing_scenePortrait);
CLEAN(ov48b_unconditional_wide_draw, FM_Exr2Framing_sceneWide);
