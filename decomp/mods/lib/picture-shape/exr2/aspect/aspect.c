#include "../../include/target/fm_picture_aspect_provider.h"
#include "fm_picture_stock_ids.h"
#include "api.h"
#include "ui/record/ui_input_settings.h"
#include "fm_ui_input.h"
#include <stdint.h>

/* Added aspects follow stock 16:9's still-mode availability, and never the
 * mode-0x2c capture path. */
bool FM_PictureShape_cropsAspect(void)
{
    const int mode = ui_input_settings.record_mode;
    return mode != 0x2c && ui_setting_value_passes_primary_flags(mode, FM_PictureShape_aspectSetting, 2);
}

bool FM_PictureShape_inStillMenu(void) { return true; }

struct FM_PictureAspect FM_PictureShape_effectiveAspect(struct FM_PictureAspect selected)
{
    return FM_PictureAspect_followCamera(selected, FM_UI_INPUT(aspect));
}
