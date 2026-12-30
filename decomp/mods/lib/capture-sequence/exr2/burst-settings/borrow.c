/* Taking the loan: the DRIVE row the user had, read from stock's own tree. */
#include "x70mod.h"
#include "x70_menu.h"
#include "fm_stock_settings.h"
#include "loan.h"

#define DRIVE_ROOT 0x80             /* menu_tree_roots: stock's DRIVE tree */

extern void ui_apply_setting(unsigned int setting, unsigned int key);
extern unsigned int ui_setting_current_value(unsigned int setting);
extern void app_copy_bytes(void *to, const void *from, unsigned int size);
extern int profile_prepare_storage(void);
extern void ui_machine_39_action_7_helper_0(void), ui_reset_record_setting_values(void);

FM_NOTICE_EVENT_DEFINE(FM_ShootingSettingsReset);

/* The selected key of a live stock setting, read on the UI task. */
static int sampled(const struct FM_StockSetting *setting, unsigned int *selected)
{
    const struct FM_SettingRef ref = {.setting = setting, .instance = FM_SETTING_LIVE};
    struct FM_StockSettings *service = FM_StockSettingsBody();
    struct FM_SettingRead read;
    if (!service || FM_StockSettingsRead(service, ref, FM_SETTING_UI_READ, &read) != FM_SETTING_READ_OK ||
        !read.has_selected) return -95;
    *selected = read.selected;
    return 0;
}

static int snapshot(void)
{
    const struct x70_menu_node *root = READ(menu_tree_roots[DRIVE_ROOT]);
    unsigned int drive, advanced, i;
    int status = sampled(FM_SETTING(AdvancedMode), &advanced);
    if (status) return status;
    status = sampled(FM_SETTING(Drive), &drive);
    if (status) return status;
    if (!root) return -95;
    /* DRIVE returns the native row for continuous shooting (the rate is
     * its leaf). ADVANCED MODE packs the row above the mode key. */
    if (drive >> 16) drive >>= 16;
    for (i = 0; i < 32; i++) {
        const struct x70_menu_node *leaf;
        if (root->children_18[i].key == X70_MENU_CHILD_END_KEY) break;
        if ((unsigned int)root->children_18[i].key != drive) continue;
        leaf = root->children_18[i].node;
        FM_BurstSettings_loan.drive = drive;
        FM_BurstSettings_loan.leaf = leaf->id_8;
        FM_BurstSettings_loan.key = ui_setting_current_value(leaf->id_8);
        FM_BurstSettings_loan.advanced = advanced;
        FM_BurstSettings_loan.valid = 1;
        return 0;
    }
    return -95;
}

int FM_BurstSettings_borrow(void)
{
    /* A second loan keeps what the user chose since the last one, DRIVE
     * included. */
    if (!FM_BurstSettings_note()) {
        const int status = snapshot();
        if (status) return status;
    }
    ui_apply_setting(SETTING_DRIVE, 0x12);
    ui_apply_setting(SETTING_RATE, 5);
    ui_apply_setting(SETTING_SHUTTER_TYPE, 1);
    ui_apply_setting(SETTING_QUALITY, 0);
    return 0;
}

FM_HOOK_CALL(profile_prepare_storage, app_copy_bytes, 2, FM_BurstSettings_save);

/* RESET stores stock's defaults, which can equal the loan's values. They are
 * the user's settings now, DRIVE included. */
static void reset(void)
{
    FM_BurstSettings_loan.valid = 0;
    ui_reset_record_setting_values();
    FM_ShootingSettingsReset_emit();
}
FM_HOOK_CALL(ui_machine_39_action_7_helper_0, ui_reset_record_setting_values, 1, reset);
