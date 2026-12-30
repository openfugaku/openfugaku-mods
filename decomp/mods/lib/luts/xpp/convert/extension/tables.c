#include "fm_lut_convert_tables.h"
#include "tables.generated.h"

const struct FM_LutConvertTables fm_extension_exports = {
    .scene_to_address = FM_LUT_SCENE_TO_ADDRESS,
    .address_to_scene = FM_LUT_ADDRESS_TO_SCENE,
    .train_tint = FM_lut_train_tint,
    .score_tint = FM_lut_score_tint,
};
