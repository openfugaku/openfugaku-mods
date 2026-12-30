/* Stock IMAGE SIZE and live-view frame estimates for XP5 added ratios. */
#include "api.h"
#include "fm_late_hooks.h"
#include "fm_stock_row_status.h"
#include "picture_shape_xp5_aspect_popup_target.generated.h"
#include "popup_math.h"

#define POPUP_FIELD(field) PICTURE_SHAPE_XP5_ASPECT_POPUP_##field

static const struct FM_Xp5AspectPopupServices *popup_services;

bool FM_Xp5AspectPopup_install(const struct FM_Xp5AspectPopupServices *services)
{
    if (!services || !services->visible || !services->size_for_key || !services->base_size ||
        !services->crop || !services->highlighted_key || !services->visible_key ||
        !services->read_ui || !services->frame_count)
        return false;

    const struct FM_Xp5AspectPopupServices *previous = 0;
    return __atomic_compare_exchange_n(&popup_services, &previous, services, false,
                                       __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE) ||
           previous == services;
}

static const struct FM_Xp5AspectPopupServices *visible_services(void)
{
    const struct FM_Xp5AspectPopupServices *services =
        __atomic_load_n(&popup_services, __ATOMIC_ACQUIRE);
    return services && services->visible() ? services : 0;
}

static bool highlight(const struct FM_Xp5AspectPopupServices *services,
                      struct FM_Xp5AspectPopupSize *size)
{
    uint32_t key;
    return services && services->highlighted_key(&key) && services->size_for_key(key, size);
}

static char *dimensions(void)
{
    const struct FM_Xp5AspectPopupServices *services = visible_services();
    struct FM_Xp5AspectPopupSize size, base;
    if (!highlight(services, &size) || !services->base_size(size.size, &base))
        return image_size_stock_dimensions();

    uint32_t dimensions[2];
    popup_crop(services, &size, &base, dimensions);

    char *text = image_size_dimensions_text;
    char number[8] = {0};
    unsigned int megapixels = image_size_megapixels(dimensions[0], dimensions[1]);

    image_size_format_number(text, dimensions[0], 5, 2);
    string_append_impl(text, "x");
    image_size_format_number(number, dimensions[1], 5, 2);
    string_append_impl(text, number);
    string_append_impl(text, "(");
    image_size_format_number(number, megapixels / 10, 3, 2);
    string_append_impl(text, number);
    string_append_impl(text, "M)   ");
    return text;
}

static uint32_t estimate(const struct FM_Xp5AspectPopupServices *services,
                         const struct FM_Xp5AspectPopupSize *size, const struct FM_Xp5AspectPopupUi *ui)
{
    uint32_t count = services->frame_count(ui, size->size, size->aspect);

    /* Stock ships the added rows without dimensions. Bound their estimates
     * by scaling the same-size 3:2 estimate in proportion to the crop area. */
    struct FM_Xp5AspectPopupSize base;
    if (!services->base_size(size->size, &base))
        return count;

    uint32_t dimensions[2];
    popup_crop(services, size, &base, dimensions);
    uint32_t full_count = services->frame_count(ui, size->size, base.aspect);
    return popup_bound_count(count, full_count, &base, dimensions);
}

static uint32_t live_count(void)
{
    const struct FM_Xp5AspectPopupServices *services = visible_services();
    struct FM_Xp5AspectPopupUi ui;
    if (services && services->read_ui(&ui) && ui.size < POPUP_SIZE_COUNT &&
        (ui.aspect == POPUP_ASPECT_65_24 || ui.aspect == POPUP_ASPECT_7_6)) {
        /* IMAGE SIZE keys are nine per still size, followed by the aspect code. */
        struct FM_Xp5AspectPopupSize row;
        if (services->size_for_key(POPUP_KEY_STRIDE * ui.size + ui.aspect, &row))
            return estimate(services, &row, &ui);
    }
    return image_size_stock_live_count();
}

static void format_count(const struct FM_Xp5AspectPopupServices *services, char *text,
                         const struct FM_Xp5AspectPopupSize *size, unsigned int digits)
{
    struct FM_Xp5AspectPopupUi ui;
    if (!text[0] || !services->read_ui(&ui))
        return;

    unsigned int width;
    uint32_t count = popup_count_format(estimate(services, size, &ui), digits, &width);
    image_size_format_number(text, count, width, 2);
}

static char *count(unsigned int digits)
{
    char *text = image_size_stock_count(digits);
    const struct FM_Xp5AspectPopupServices *services = visible_services();
    struct FM_Xp5AspectPopupSize size;
    if (highlight(services, &size))
        format_count(services, text, &size, digits);
    return text;
}

static char *menu_row_count(unsigned int visible_row, unsigned int digits, unsigned int mode)
{
    char *text = image_size_stock_row_count(visible_row, digits, mode);
    const struct FM_Xp5AspectPopupServices *services = visible_services();
    uint32_t key;
    struct FM_Xp5AspectPopupSize size;
    if (services && services->visible_key(visible_row, &key) && services->size_for_key(key, &size))
        format_count(services, text, &size, digits);
    return text;
}

/* Keep these out of the loader's early hook table. The two popup painters
 * and the shooting menu have distinct overlay call sites. */
const FM_LateHook FM_LateHook_deferred_aspect_popup[] = {
    {POPUP_FIELD(ASPECT_POPUP_ALT_COUNT_SITE), (uintptr_t)count,
     POPUP_FIELD(ASPECT_POPUP_ALT_COUNT_WORD), 1},
    {POPUP_FIELD(ASPECT_POPUP_ALT_DIMENSIONS_SITE), (uintptr_t)dimensions,
     POPUP_FIELD(ASPECT_POPUP_ALT_DIMENSIONS_WORD), 1},
    {POPUP_FIELD(ASPECT_POPUP_COUNT_SITE), (uintptr_t)count,
     POPUP_FIELD(ASPECT_POPUP_COUNT_WORD), 1},
    {POPUP_FIELD(ASPECT_POPUP_DIMENSIONS_SITE), (uintptr_t)dimensions,
     POPUP_FIELD(ASPECT_POPUP_DIMENSIONS_WORD), 1},
    {POPUP_FIELD(ASPECT_MENU_COUNT_SITE), (uintptr_t)count,
     POPUP_FIELD(ASPECT_MENU_COUNT_WORD), 1},
    {POPUP_FIELD(ASPECT_MENU_DIMENSIONS_SITE), (uintptr_t)dimensions,
     POPUP_FIELD(ASPECT_MENU_DIMENSIONS_WORD), 1},
    {POPUP_FIELD(ASPECT_MENU_ROW_COUNT_SITE), (uintptr_t)menu_row_count,
     POPUP_FIELD(ASPECT_MENU_ROW_COUNT_WORD), 1},
    {POPUP_FIELD(ASPECT_LIVE_COUNT_SITE), (uintptr_t)live_count,
     POPUP_FIELD(ASPECT_LIVE_COUNT_WORD), 1},
    {POPUP_FIELD(ASPECT_LIVE_ALT_COUNT_SITE), (uintptr_t)live_count,
     POPUP_FIELD(ASPECT_LIVE_ALT_COUNT_WORD), 1},
};

void FM_Xp5AspectPopup_tryHooks(void)
{
    static unsigned int install_state;
    if (!visible_services() ||
        *(const volatile uint8_t *)(uintptr_t)POPUP_FIELD(UILIB_TEXT_READY) != 1)
        return;

    unsigned int idle = 0;
    if (!__atomic_compare_exchange_n(&install_state, &idle, 1, false,
                                      __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
        return;

    for (unsigned int i = 0; i < sizeof FM_LateHook_deferred_aspect_popup /
                                  sizeof *FM_LateHook_deferred_aspect_popup; ++i) {
        FM_LateHookResult result;
        FM_LateHook_apply(&FM_LateHook_deferred_aspect_popup[i], &result);
        if (result.result != FM_LateHookStatus_WRITTEN &&
            result.result != FM_LateHookStatus_ALREADY_WRITTEN) {
            __atomic_store_n(&install_state, 0, __ATOMIC_RELEASE);
            return;
        }
    }
    __atomic_store_n(&install_state, 2, __ATOMIC_RELEASE);
}

static void FM_AspectPopup_onRow(const struct FM_StockRowStatus *row)
{
    if (row->setting == POPUP_FIELD(IMAGE_SIZE_VALUE_NODE_SETTING))
        FM_Xp5AspectPopup_tryHooks();
}
FM_ON(FM_StockRowStatus, FM_AspectPopup_onRow);
