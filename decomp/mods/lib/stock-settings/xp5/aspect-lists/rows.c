#include "../../include/fm_stock_row_status.h"
#include "stock_settings_xp5_aspect_lists_target.generated.h"
#include "visibility.h"

enum {
    ASPECT_KEY_65_24 = 39, ASPECT_KEY_7_6 = 41,
    IMAGE_SIZE_STRIDE = 9, IMAGE_SIZE_KEYS = 27,
    IMAGE_SIZE_ASPECT_65_24 = 4, IMAGE_SIZE_ASPECT_7_6 = 6,
};

static void aspect_rows(const struct FM_StockRowStatus *row)
{
    if (!FM_Xp5AspectLists_visible())
        return;
    if (row->setting == STOCK_SETTINGS_XP5_ASPECT_LISTS_ASPECT_FN_NODE_SETTING &&
        (row->key == ASPECT_KEY_65_24 || row->key == ASPECT_KEY_7_6))
        *row->status = 0;
    if (row->setting == STOCK_SETTINGS_XP5_ASPECT_LISTS_IMAGE_SIZE_VALUE_NODE_SETTING &&
        row->key < IMAGE_SIZE_KEYS &&
        (row->key % IMAGE_SIZE_STRIDE == IMAGE_SIZE_ASPECT_65_24 ||
         row->key % IMAGE_SIZE_STRIDE == IMAGE_SIZE_ASPECT_7_6))
        *row->status = 0;
}
FM_ON(FM_StockRowStatus, aspect_rows);
