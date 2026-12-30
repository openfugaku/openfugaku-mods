/* PIXEL remains the stock combined size/aspect action. The native IMAGE
 * SIZE menus independently edit size; their preserved aspect hook applies
 * after this action explicitly selects its stock crop. */
#include "x70mod.h"
#include "fm_action.h"
#include "fm_event.h"
#include "api.h"
#include "shape_aspect_ratio_stock_ids.generated.h"
#include "shape_aspect.h"
#include "x70_mod_settings.h"
#include "x70_stock_actions.h"
#include "ui/record/ui_input_settings.h"
#include "fm_ui_input.h"
X70_SHARED int shape_stock_pixel_status;
static unsigned int current(void)
{
    image_aspect_ratio_t aspect_ratio=shape_aspect_ratio_current();
    unsigned int aspect=shape_native_aspect(aspect_ratio);
    unsigned int size=FM_UI_INPUT(ea_pixel);
    return size<3 && shape_aspect_ratio_native(aspect_ratio) ? 4*size+aspect : X70_MOD_VALUE_NONE;
}
static void apply(unsigned int key)
{
    unsigned int aspect=key%4, size=key/4;
    int index;
    if (size>=3 || aspect<1 || aspect>3) return;
    /* ASPECT RATIO's own action selects the ratio; its keys are places in the enabled catalog. */
    index=shape_aspect_ratio_index(aspect==2 ? IMAGE_ASPECT_RATIO(16,9) :
        aspect==3 ? IMAGE_ASPECT_RATIO(1,1) : IMAGE_ASPECT_RATIO(3,2),1);
    if (index>=0) (void)FM_Action_apply(FM_Action_find("aspect_ratio"),(uint32_t)index);
    ui_apply_setting(SHAPE_ASPECT_RATIO_NATIVE_PIXEL_SETTING,key);
}
static const struct x70_stock_action_provider pixel = {SHAPE_ASPECT_RATIO_NATIVE_PIXEL_SETTING,current,apply};
static void init(void) { shape_stock_pixel_status=x70_stock_action_register(&pixel); }
FM_ON(FM_BootScreenOn, init);
