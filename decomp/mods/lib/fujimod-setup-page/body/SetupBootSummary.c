/* BOOT SETUP on FUJIMOD SET-UP: how the camera boots FujiMod, above what
 * that means: AUTOMATIC's note, or the keys MANUAL takes. */
#include "setup_page_parts.h"

static void SetupBootSummary(const struct FM_MenuView *view)
{
    const struct Focal_Theme *theme = Focal_theme();
    const int automatic = FM_Setup_state()->boot == FM_SETUP_BOOT_AUTOMATIC;
    CLAY(FOCAL_ID("boot-row"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM},
    }) {
        /* MANUAL's keys take the place of the detail line, which a blank
         * detail keeps open. */
        FOCAL_GROUP_ROW("setup", .title = view->node->label.utf8,
                        .value = view->node->value.utf8,
                        .detail = automatic ? SETUP_AUTOMATIC_NOTE : " ");
        if (!automatic) CLAY(FOCAL_ID("manual"), {
            .layout = {.padding = {theme->group.padding_left, 0, 0, 16}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                         .attachPoints = {CLAY_ATTACH_POINT_LEFT_BOTTOM,
                                          CLAY_ATTACH_POINT_LEFT_BOTTOM}},
        }) { FM_SetupPage_bootInstructions(theme->group.secondary); }
    }
}
FM_MENU_VIEW(SetupBootSummary);
