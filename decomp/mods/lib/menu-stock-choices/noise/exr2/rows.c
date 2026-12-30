/* NOISE REDUCTION levels below -2 in EXR II's own lists: four rows after the
 * stock keys 0..4. development/exr2/noise-floor holds the choice. */
#include "x70mod.h"
#include "fm_event.h"
#include "fm_menu_shooting.h"
#include "api.h"
#include "x70_menu.h"
#include "x70_lifetime.h"
#include "x70_bitmaps.h"
#include "x70_walkthrough_native.h"
#include "noise_reduction_setting.generated.h"
#include "target/fm_noise_floor_port.h"
#include "x70_level_labels.h"

#define STOCK_RECORD_COUNT 5u
#define STOCK_LEVEL_RECORD 4u /* stock key 0 (-2), the record the new rows copy */

extern struct x70_menu_node ui_noise_reduction_menu_node, ui_noise_reduction_q_node,
    ui_shooting_menu_node;
extern const struct x70_menu_child ui_noise_reduction_menu_children[], ui_noise_reduction_q_children[];
extern const struct x70_menu_record ui_noise_reduction_menu_records[], ui_noise_reduction_q_records[];
extern struct x70_menu_child x70_menu_shooting_children[];
extern struct x70_menu_record x70_menu_shooting_records[];
extern const struct x70_bitmap_resource noise_reduction_q_luma_off, noise_reduction_q_color_low,
    noise_reduction_q_speckle, noise_reduction_q_off;

/* The SHOOTING MENU row and its popup title; init takes the icon from the
 * stock row's label so the NR icon stays beside the new name. */
static struct x70_text_resource noise_reduction_menu_label __attribute__((used, aligned(4))) = {
    .magic=X70_TEXT_RESOURCE_MAGIC, .text="HIGH ISO NR", .row_label=1
};
X70_TEXT_RESOURCE(noise_reduction_luma_off_label) = {.magic=X70_TEXT_RESOURCE_MAGIC, .text="LUMA NR OFF"};
X70_TEXT_RESOURCE(noise_reduction_color_low_label) = {.magic=X70_TEXT_RESOURCE_MAGIC, .text="COLOR NR LOW"};
X70_TEXT_RESOURCE(noise_reduction_speckle_label) = {.magic=X70_TEXT_RESOURCE_MAGIC, .text="SPECKLE NR ONLY"};
X70_TEXT_RESOURCE(noise_reduction_off_label) = {.magic=X70_TEXT_RESOURCE_MAGIC, .text="NR OFF"};
/* A row's value beside the NOISE REDUCTION label is short, as stock's are. */
X70_TEXT_RESOURCE(noise_reduction_luma_off_value) = {.magic=X70_TEXT_RESOURCE_MAGIC, .text="LNR"};
X70_TEXT_RESOURCE(noise_reduction_color_low_value) = {.magic=X70_TEXT_RESOURCE_MAGIC, .text="CNR"};
X70_TEXT_RESOURCE(noise_reduction_speckle_value) = {.magic=X70_TEXT_RESOURCE_MAGIC, .text="SNR"};
X70_TEXT_RESOURCE(noise_reduction_off_value) = {.magic=X70_TEXT_RESOURCE_MAGIC, .text="OFF"};

/* Stock row order: keys 4,3,2,1,0, then the four extra keys, then END.
 * While the feature is hidden the list ends after the stock rows. */
static struct x70_menu_child children[] = {
    {4,0}, {3,0}, {2,0}, {1,0}, {0,0},
    {FM_NOISE_EXR2_LUMA_OFF,0}, {FM_NOISE_EXR2_COLOR_LOW,0}, {FM_NOISE_EXR2_SPECKLE,0}, {FM_NOISE_EXR2_OFF,0}, {X70_MENU_CHILD_END_KEY,0}
};
#define RECORD_COUNT 9u
static struct x70_menu_record menu_records[RECORD_COUNT], q_records[RECORD_COUNT];

/* EDIT/SAVE CUSTOM SETTING keeps its stock rows: recipes replaces that
 * editor and names a recipe's level from the SHOOTING MENU rows.
 * The new rows copy the key-0 row of their node. Menu rows show the short
 * value in word 0 (the SHOOTING MENU row and recipe pages) and the full name
 * in word 1 (the choice list); Q rows keep the stock frame in word 0 and
 * show the level's artwork in word 1. */
static void label_row(struct x70_menu_record *record, unsigned int value, unsigned int name)
{
    record->word[0] = value;
    record->word[1] = name;
}

static void init(void)
{
    unsigned int i;
    for (i = 0; i < STOCK_RECORD_COUNT; ++i) {
        menu_records[i] = ui_noise_reduction_menu_records[i];
        q_records[i] = ui_noise_reduction_q_records[i];
        /* FM_NoiseFloor_showRows names the stock levels with X100VI numbers, +2 .. -2
         * for the rows of keys 4 .. 0 ("(+2) HIGH" becomes "+2"). */
    }
    for (i = STOCK_RECORD_COUNT; i < RECORD_COUNT; ++i) {
        menu_records[i] = ui_noise_reduction_menu_records[STOCK_LEVEL_RECORD];
        q_records[i] = ui_noise_reduction_q_records[STOCK_LEVEL_RECORD];
    }
    label_row(&menu_records[5], X70_RESOURCE_ID(noise_reduction_luma_off_value),
              X70_RESOURCE_ID(noise_reduction_luma_off_label));
    label_row(&menu_records[6], X70_RESOURCE_ID(noise_reduction_color_low_value),
              X70_RESOURCE_ID(noise_reduction_color_low_label));
    label_row(&menu_records[7], X70_RESOURCE_ID(noise_reduction_speckle_value),
              X70_RESOURCE_ID(noise_reduction_speckle_label));
    label_row(&menu_records[8], X70_RESOURCE_ID(noise_reduction_off_value),
              X70_RESOURCE_ID(noise_reduction_off_label));
    q_records[5].word[1] = X70_RESOURCE_ID(noise_reduction_q_luma_off);
    q_records[6].word[1] = X70_RESOURCE_ID(noise_reduction_q_color_low);
    q_records[7].word[1] = X70_RESOURCE_ID(noise_reduction_q_speckle);
    q_records[8].word[1] = X70_RESOURCE_ID(noise_reduction_q_off);
    FM_NoiseFloor_showRows();
}
FM_ON(FM_BootScreenOn, init);

/* The rows, choice labels and SHOOTING MENU label follow the feature:
 * hidden, they are stock's. */
static struct x70_menu_record *shooting_row;
static unsigned int stock_row_words[2];
void FM_NoiseFloor_showRows(void)
{
    unsigned int i, hidden = FM_NoiseFloor_hidden();
    children[STOCK_RECORD_COUNT].key = hidden ? X70_MENU_CHILD_END_KEY : (int)FM_NOISE_EXR2_LUMA_OFF;
    for (i = 0; i < STOCK_RECORD_COUNT; ++i)
        menu_records[i].word[1] = hidden ? ui_noise_reduction_menu_records[i].word[1] : X70_LEVEL_LABEL(2 - (int)i);
    if (shooting_row) {
        shooting_row->word[0] = hidden ? stock_row_words[0] : X70_RESOURCE_ID(noise_reduction_menu_label);
        shooting_row->word[1] = hidden ? stock_row_words[1] : X70_RESOURCE_ID(noise_reduction_menu_label);
    }
}

/* lib/menu-shooting emits this after its stock-row bind, so the HIGH ISO NR
 * label wins without depending on BootBackground subscriber order. */
static void rename_shooting_row(void)
{
    unsigned int i;
    for (i = 0; x70_menu_shooting_children[i].key != X70_MENU_CHILD_END_KEY; ++i) {
        if ((unsigned int)x70_menu_shooting_children[i].key == NOISE_REDUCTION_MENU_KEY) {
            shooting_row = &x70_menu_shooting_records[i];
            stock_row_words[0] = shooting_row->word[0];
            stock_row_words[1] = shooting_row->word[1];
            noise_reduction_menu_label.icon = stock_row_words[0];
            FM_NoiseFloor_showRows();
            return;
        }
    }
}
FM_ON(FM_MenuShootingBound, rename_shooting_row);

X70_MENU_NODE_WORD(ui_noise_reduction_menu_node, 0x18, children, ui_noise_reduction_menu_children, FM_PHASE_STARTUP);
X70_MENU_NODE_WORD(ui_noise_reduction_menu_node, 0x1c, menu_records, ui_noise_reduction_menu_records, FM_PHASE_MAIN);
X70_MENU_NODE_WORD(ui_noise_reduction_q_node, 0x18, children, ui_noise_reduction_q_children, FM_PHASE_STARTUP);
X70_MENU_NODE_WORD(ui_noise_reduction_q_node, 0x1c, q_records, ui_noise_reduction_q_records, FM_PHASE_MAIN);

NATIVE_LAYOUT;
NATIVE_SETTING(noise_reduction_menu,noise_reduction_menu,(unsigned int)&ui_noise_reduction_menu_node,NOISE_REDUCTION_SETTING,
    (const unsigned int *)children,0,9,0,0,0,(unsigned int)&noise_reduction_value,1,
    (unsigned int)&ui_shooting_menu_node,NOISE_REDUCTION_MENU_KEY);
NATIVE_SETTING(noise_reduction_quick,noise_reduction_menu,(unsigned int)&ui_noise_reduction_q_node,NOISE_REDUCTION_SETTING,
    (const unsigned int *)children,0,9,0,0,0,(unsigned int)&noise_reduction_value,2,0,0);
