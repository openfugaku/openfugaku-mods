#include "api.h"
#include "fm_xp5_aspect_access.h"
#include "stock_settings_xp5_aspect_access_target.generated.h"

struct FM_PopupContext {
    uint32_t kind, node, layout, mode, flags, setting;
    uint32_t navigation[2];
    int8_t row;
    uint8_t rest[15];
    uint32_t first_visible_row;
};

_Static_assert(sizeof(struct FM_PopupContext) == STOCK_SETTINGS_XP5_ASPECT_ACCESS_IMAGE_SIZE_CONTEXT_BYTES,
               "Stock IMAGE SIZE context layout");
_Static_assert(4 ==
               STOCK_SETTINGS_XP5_ASPECT_ACCESS_IMAGE_SIZE_ROW_DESCRIPTOR_WORDS,
               "Stock IMAGE SIZE row descriptor layout");

static bool menu_context(const struct FM_PopupContext *context)
{
    return context->node == STOCK_SETTINGS_XP5_ASPECT_ACCESS_IMAGE_SIZE_VALUE_NODE_INDEX &&
           context->setting == STOCK_SETTINGS_XP5_ASPECT_ACCESS_IMAGE_SIZE_VALUE_NODE_SETTING;
}

bool FM_Xp5Aspect_highlightedKey(uint32_t *key)
{
    struct FM_PopupContext context;
    image_size_read_context(&context);
    bool popup = context.node == STOCK_SETTINGS_XP5_ASPECT_ACCESS_IMAGE_SIZE_POPUP_NODE_INDEX &&
                 context.setting == STOCK_SETTINGS_XP5_ASPECT_ACCESS_IMAGE_SIZE_POPUP_NODE_SETTING;
    if ((!popup && !menu_context(&context)) || context.row < 0)
        return false;

    uint32_t descriptor[STOCK_SETTINGS_XP5_ASPECT_ACCESS_IMAGE_SIZE_ROW_DESCRIPTOR_WORDS];
    if (!image_size_read_row(context.node, context.setting, context.row, descriptor))
        return false;
    *key = descriptor[0];
    return true;
}

bool FM_Xp5Aspect_visibleKey(uint32_t visible_row, uint32_t *key)
{
    struct FM_PopupContext context;
    image_size_read_context(&context);
    if (!menu_context(&context))
        return false;

    /* Stock resolves the scroll window and skips hidden descriptors. */
    uint32_t descriptor[STOCK_SETTINGS_XP5_ASPECT_ACCESS_IMAGE_SIZE_ROW_DESCRIPTOR_WORDS];
    if (!image_size_read_visible_row(context.node, context.setting, context.first_visible_row,
                                     visible_row, descriptor))
        return false;
    *key = descriptor[0];
    return true;
}

#define UI_WORD(field) words[STOCK_SETTINGS_XP5_ASPECT_ACCESS_ASPECT_UI_STATE_##field##_OFFSET / sizeof(*words)]

bool FM_Xp5Aspect_readUi(struct FM_Xp5AspectUi *ui)
{
    const uint32_t *words = aspect_ui_state_pointer;
    if (!words)
        return false;
    *ui = (struct FM_Xp5AspectUi){
        .size = UI_WORD(SIZE), .quality = UI_WORD(QUALITY), .aspect = UI_WORD(ASPECT),
        .flag = UI_WORD(FLAG), .bank = UI_WORD(BANK), .display = UI_WORD(DISPLAY), .dtc = UI_WORD(DTC),
    };
    return true;
}

uint32_t FM_Xp5Aspect_frameCount(const struct FM_Xp5AspectUi *ui, uint32_t size, uint32_t aspect)
{
    const uint32_t *storage = image_size_storage_state_pointer;
    const uint32_t *counts = storage + STOCK_SETTINGS_XP5_ASPECT_ACCESS_IMAGE_SIZE_STORAGE_COUNT_OFFSET /
                                      sizeof(*storage);
    return counts[image_size_count_index(ui->flag, ui->bank, size, ui->quality, aspect)];
}
