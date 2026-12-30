/* ULTRAFINE and ULTRAFINE+RAW in EXR II's own IMAGE QUALITY lists: two rows
 * after the stock keys 0..4. encoder/exr2/ultrafine holds the choice. */
#include "x70mod.h"
#include "fm_event.h"
#include "x70_menu.h"
#include "x70_bitmaps.h"
#include "x70_walkthrough_native.h"
/* The body's IMAGE QUALITY row key (X70 0x3d, X100T 0x41), from lib/menu-shooting. */
#include "menu_shooting_quality.h"
#include "target/fm_ultrafine_port.h"

extern struct x70_menu_node ui_jpeg_quality_menu_node, ui_jpeg_quality_fn_node, ui_jpeg_quality_q_node, ui_shooting_menu_node;
extern const struct x70_menu_child ui_jpeg_quality_q_children[];
extern const struct x70_menu_record ui_jpeg_quality_q_records[];
extern const struct x70_menu_child ui_jpeg_quality_children[];
extern const struct x70_menu_record ui_jpeg_quality_records[];
/* lib/stock-display/exr2/ultrafine owns the artwork and the full labels. */
extern const struct x70_bitmap_resource jpeg_ultra_fine_sidebar, jpeg_ultra_fine_q,
    jpeg_ultra_fine_raw_sidebar, jpeg_ultra_fine_raw_q;
extern const struct x70_text_resource jpeg_max_label, jpeg_max_raw_label;
/* The menu row's compact value (record word 0), as stock writes F, N and
 * F+RAW: the letter in the stock font, then + and the native RAW glyph U+F05A. */
X70_TEXT_RESOURCE(jpeg_max_compact) = {.magic=X70_TEXT_RESOURCE_MAGIC, .text="U"};
X70_TEXT_RESOURCE(jpeg_max_raw_compact) = {.magic=X70_TEXT_RESOURCE_MAGIC, .text="U+\xef\x81\x9a"};
static struct x70_menu_child children[] = {
    {0,0}, {1,0}, {2,0}, {3,0}, {4,0}, {FM_ULTRAFINE_KEY,0}, {FM_ULTRAFINE_RAW_KEY,0}, {X70_MENU_CHILD_END_KEY,0}
};
static struct x70_menu_record records[7], q_records[7];


static void init(void)
{
    unsigned int i;
    for (i=0; i<5; ++i) {
        records[i] = ui_jpeg_quality_records[i];
        q_records[i] = ui_jpeg_quality_q_records[i];
    }
    records[5] = ui_jpeg_quality_records[0];
    records[5].word[0] = X70_RESOURCE_ID(jpeg_max_compact);
    records[5].word[1] = X70_RESOURCE_ID(jpeg_max_label);
    q_records[5] = ui_jpeg_quality_q_records[0];
    records[5].word[5] = X70_RESOURCE_ID(jpeg_ultra_fine_sidebar);
    records[5].word[6] = X70_RESOURCE_ID(jpeg_max_label);
    q_records[5].word[0] = X70_RESOURCE_ID(jpeg_ultra_fine_q);
    records[6] = ui_jpeg_quality_records[2];
    records[6].word[0] = X70_RESOURCE_ID(jpeg_max_raw_compact);
    records[6].word[1] = X70_RESOURCE_ID(jpeg_max_raw_label);
    records[6].word[5] = X70_RESOURCE_ID(jpeg_ultra_fine_raw_sidebar);
    records[6].word[6] = X70_RESOURCE_ID(jpeg_max_raw_label);
    q_records[6] = ui_jpeg_quality_q_records[2];
    q_records[6].word[0] = X70_RESOURCE_ID(jpeg_ultra_fine_raw_q);
}
FM_ON(FM_BootScreenOn, init);
/* Withdrawn: IMAGE QUALITY lists stock's five rows. The first five records
 * are unmodified copies of stock's. */
void FM_UltrafineRows_show(int offered)
{
    children[5].key = offered ? FM_ULTRAFINE_KEY : X70_MENU_CHILD_END_KEY;
}
X70_MENU_NODE_WORD(ui_jpeg_quality_menu_node, 0x18, children, ui_jpeg_quality_children, FM_PHASE_STARTUP);
X70_MENU_NODE_WORD(ui_jpeg_quality_menu_node, 0x1c, records, ui_jpeg_quality_records, FM_PHASE_MAIN);
X70_MENU_NODE_WORD(ui_jpeg_quality_fn_node, 0x18, children, ui_jpeg_quality_children, FM_PHASE_STARTUP);
X70_MENU_NODE_WORD(ui_jpeg_quality_fn_node, 0x1c, records, ui_jpeg_quality_records, FM_PHASE_MAIN);

X70_MENU_NODE_WORD(ui_jpeg_quality_q_node, 0x18, children, ui_jpeg_quality_q_children, FM_PHASE_STARTUP);
X70_MENU_NODE_WORD(ui_jpeg_quality_q_node, 0x1c, q_records, ui_jpeg_quality_q_records, FM_PHASE_MAIN);

NATIVE_LAYOUT;
NATIVE_SETTING(jpeg_max_menu,jpeg_max_menu,(unsigned int)&ui_jpeg_quality_menu_node,SHOOTING_SETTING_QUALITY,
    (const unsigned int *)children,0,7,0,0,0,(unsigned int)&jpeg_max_value,1,
    (unsigned int)&ui_shooting_menu_node,SHOOTING_KEY_QUALITY);
NATIVE_SETTING(jpeg_max_function,jpeg_max_menu,(unsigned int)&ui_jpeg_quality_fn_node,SHOOTING_SETTING_QUALITY,
    (const unsigned int *)children,0,7,0,0,0,(unsigned int)&jpeg_max_value,4,0,0);

NATIVE_SETTING(jpeg_max_quick,jpeg_max_menu,(unsigned int)&ui_jpeg_quality_q_node,SHOOTING_SETTING_QUALITY,
    (const unsigned int *)children,0,7,0,0,0,(unsigned int)&jpeg_max_value,2,0,0);
