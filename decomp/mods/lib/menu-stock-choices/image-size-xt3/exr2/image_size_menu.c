/* Size-only native IMAGE SIZE views. Preserve all stock nodes and metadata;
 * the independent aspect is selected in SHAPE & ASPECT. */
#include "x70mod.h"
#include "fm_event.h"
#include "fm_decimal.h"
#include "shape_aspect.h"
#include "api.h"
#include "shape_aspect_ratio_stock_ids.generated.h"
#include "x70_stock_menu.h"
#include "x70_menu.h"
#include "x70_resources.h"
#include "x70_walkthrough_native.h"
#include "ui/record/ui_input_settings.h"
#include "shape_image_size_artwork.h"
#include "fm_ui_input.h"

/* The body's own L/M/S 3:2 label texts (X70 0x30e.., X100T 0x2cb..). */
X70_STOCK_PREFIX_TEXT(shape_size_l,SHAPE_ASPECT_RATIO_NATIVE_SIZE_L_TEXT,"");
X70_STOCK_PREFIX_TEXT(shape_size_m,SHAPE_ASPECT_RATIO_NATIVE_SIZE_M_TEXT,"");
X70_STOCK_PREFIX_TEXT(shape_size_s,SHAPE_ASPECT_RATIO_NATIVE_SIZE_S_TEXT,"");

/* Native choice keys, committed size classes and retained stock record rows.
 * The real popup children and unloaded walkthrough inventory share this list. */
#define SIZE_OPTIONS(X) X(1,0,0) X(5,1,3) X(9,2,6)
#define SIZE_CHILD(key,value,record) {key,0},
static const struct x70_menu_child size_children[] = {
    SIZE_OPTIONS(SIZE_CHILD) {X70_MENU_CHILD_END_KEY,0}
};
#define SIZE_VALUE(key,value,record) value,
static const unsigned int size_values[] = {SIZE_OPTIONS(SIZE_VALUE)};
#define SIZE_RECORD(key,value,record) record,
static const unsigned char size_record_indices[] = {SIZE_OPTIONS(SIZE_RECORD)};
static const enum shape_size_native_resource size_native_resources[] = {
    SHAPE_SIZE_L_NATIVE_RESOURCE, SHAPE_SIZE_M_NATIVE_RESOURCE, SHAPE_SIZE_S_NATIVE_RESOURCE
};
static struct x70_menu_record regular_records[3],quick_records[3];
X70_MENU_NODE_WORD(ui_image_size_picker_node,0x18,size_children,(unsigned int)ui_image_size_children, FM_PHASE_STARTUP);
X70_MENU_NODE_WORD(ui_image_size_picker_node,0x1c,regular_records,(unsigned int)ui_image_size_records, FM_PHASE_MAIN);
X70_MENU_NODE_WORD(ui_image_size_fn_picker_node,0x18,size_children,(unsigned int)ui_image_size_children, FM_PHASE_STARTUP);
X70_MENU_NODE_WORD(ui_image_size_fn_picker_node,0x1c,regular_records,(unsigned int)ui_image_size_records, FM_PHASE_MAIN);
X70_MENU_NODE_WORD(ui_image_size_q_picker_node,0x18,size_children,(unsigned int)ui_image_size_q_children, FM_PHASE_STARTUP);
X70_MENU_NODE_WORD(ui_image_size_q_picker_node,0x1c,quick_records,(unsigned int)ui_image_size_q_records, FM_PHASE_MAIN);

NATIVE_LAYOUT;
NATIVE_SETTING(shape_image_size_menu,shape_image_size_menu,(unsigned int)ui_image_size_picker_node,SHAPE_ASPECT_RATIO_NATIVE_PIXEL_SETTING,
    (const unsigned int *)size_children,size_values,3,0,0,0,
    (unsigned int)&FM_UI_INPUT(ea_pixel),1,0xa9cc2c,0x3b);
NATIVE_SETTING(shape_image_size_function,shape_image_size_menu,(unsigned int)ui_image_size_fn_picker_node,SHAPE_ASPECT_RATIO_NATIVE_PIXEL_SETTING,
    (const unsigned int *)size_children,size_values,3,0,0,0,
    (unsigned int)&FM_UI_INPUT(ea_pixel),4,0,0);
NATIVE_SETTING(shape_image_size_quick,shape_image_size_menu,(unsigned int)ui_image_size_q_picker_node,SHAPE_ASPECT_RATIO_NATIVE_PIXEL_SETTING,
    (const unsigned int *)size_children,size_values,3,0,0,0,
    (unsigned int)&FM_UI_INPUT(ea_pixel),2,0xa9c524,0);

unsigned int shape_current_image_size(void)
{
    int size = FM_UI_INPUT(ea_pixel);
    return size >= 0 && size <= 2 ? 1 + 4 * size : 1;
}

/* Popup and Fn records show the size-only native badge (word5); the Quick
 * view keeps its copied word1. */
enum size_record_view { SIZE_RECORD_POPUP, SIZE_RECORD_QUICK };
static void fill(struct x70_menu_record *records,
                 const struct x70_menu_record *stock_records, enum size_record_view view)
{
    unsigned int i;
    const unsigned int labels[] = {X70_RESOURCE_ID(shape_size_l),X70_RESOURCE_ID(shape_size_m),X70_RESOURCE_ID(shape_size_s)};
    for(i=0;i<3;++i) {
        records[i]=stock_records[size_record_indices[i]];
        records[i].word[0]=labels[i];
        if (view==SIZE_RECORD_POPUP) {
            records[i].word[1]=labels[i];
            records[i].word[5]=size_native_resources[i];
        }
    }
}
static const char *describe_size(unsigned int key)
{
    static char text[FM_IMAGE_SIZE_TEXT_BYTES];
    unsigned int i, width, height;
    for (i = 0; i < sizeof size_values / sizeof size_values[0]; ++i) {
        if ((unsigned int)size_children[i].key != key) continue;
        if (!image_size_dimensions(size_values[i], shape_aspect_ratio_current(), &width, &height))
            return 0;
        FM_formatImageSize(text, width, height);
        return text;
    }
    return 0;
}

static void init(void)
{
    x70_resources_popup_footer_add(SHAPE_ASPECT_RATIO_NATIVE_PIXEL_SETTING, 0, describe_size);
    fill(regular_records,(const void*)ui_image_size_records,SIZE_RECORD_POPUP);
    fill(quick_records,(const void*)ui_image_size_q_records,SIZE_RECORD_QUICK);
}
FM_ON(FM_BootScreenOn, init);
