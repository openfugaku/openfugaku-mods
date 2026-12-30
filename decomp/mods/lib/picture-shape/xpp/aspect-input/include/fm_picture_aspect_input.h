#ifndef FM_PICTURE_ASPECT_INPUT_H
#define FM_PICTURE_ASPECT_INPUT_H

#include "../../../include/target/fm_picture_aspect_provider.h"
#include "fm_picture_stock_ids.h"

/* INPUT eAspect and the INPUT block, whose first byte is eRecordMode (target symbols). */
extern volatile unsigned char input_aspect[], input_settings[];
extern int ui_setting_value_passes_primary_flags(int record_mode, unsigned int setting, unsigned int value);

/* Added aspects follow stock 16:9's still-mode availability, and never the
 * mode-0x2c capture path. */
static inline bool crops_aspect(void)
{
    const int mode = input_settings[0];
    return mode != 0x2c && ui_setting_value_passes_primary_flags(mode, FM_PictureShape_aspectSetting, 2);
}

#endif
