#include "../../include/fm_stock_picture_aspect.h"
#include "x70mod.h"
#include "api.h"
#include "fm_picture_aspect.h"
#include "target/fm_picture_aspect_provider.h"
#include "shape_stock_ids.generated.h"
#include "ui/record/ui_input_settings.h"
#include "fm_ui_input.h"

/* IMAGE SIZE is size-only: its rows join a size with an aspect, and the size a row sets keeps
 * the aspect chosen apart from it. */
static void preserve_size_aspect(int ignored)
{
    (void)ignored;
    ui_input_set_aspect(FM_UI_INPUT(aspect));
}
FM_HOOK_CALL(ui_apply_setting, ui_input_set_aspect, 1, preserve_size_aspect);

enum FM_StockAspectHolder FM_StockPictureAspect_holder(uint16_t width, uint16_t height)
{
    const struct FM_PictureAspect aspect = {width, height};
    const unsigned int native = FM_PictureAspect_native(aspect);
    const bool stock = native != FM_CAMERA_ASPECT_3_2 || FM_PictureAspect_equal(aspect, 3, 2);
    const bool taken = stock ?
        ui_setting_value_passes_primary_flags(ui_input_settings.record_mode, SHAPE_NATIVE_ASPECT_SETTING, native) :
        FM_PictureShape_cropsAspect();
    return taken ? FM_StockAspectHolder_SELECTION : FM_StockAspectHolder_NONE;
}

bool FM_StockPictureAspect_set(uint16_t width, uint16_t height)
{
    ui_input_set_aspect(FM_PictureAspect_native((struct FM_PictureAspect){width, height}));
    ui_save_aspect_input_code();
    ui_reconcile_record_setting_availability(0);
    ui_reset_and_save_electronic_zoom_position(1);
    ui_input_swap_state(0);
    return true;
}

bool FM_StockPictureAspect_offered(void) { return true; }
