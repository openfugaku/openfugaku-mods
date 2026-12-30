/* The DRIVE row commits the stock FILM SIMULATION BKT capture mode, then
 * marks this mod as its owner so the capture hooks develop bracket slots. */
#include "fm_event.h"
#include "x70mod.h"
#include "x70_drive_modes.h"
#include "x70_menu.h"
#include "fm_projection_keys.h"
#include "x70_stock_actions.h"
#include "fujimod_actions.h"
#include "custom_settings_bkt.h"
#include "drive_activation.h"

extern struct x70_menu_node ui_shooting_menu_node;

static const char *const labels[]={"ON"};
static const char *const names[]={"on"};
X70_SHARED int FM_customSettingsBkt_driveSetting;
X70_SHARED int FM_customSettingsBkt_driveStatus;
X70_SHARED unsigned int FM_customSettingsBkt_driveKey;
X70_SHARED unsigned int FM_customSettingsBkt_driveIcon;
X70_SHARED unsigned int FM_customSettingsBkt_driveActivations;
X70_SHARED const char *FM_customSettingsBkt_driveLabel="CUSTOM SETTINGS BKT";
X70_SHARED static struct x70_drive_mode drive_mode;

static unsigned int count(const struct x70_menu_item *item)
{(void)item;return 1;}
static const char *label(const struct x70_menu_item *item,unsigned int index)
{(void)item;return index ? "" : labels[0];}
static int current(const struct x70_menu_item *item)
{(void)item;return FM_customSettingsBkt_drive ? 1 : 0;}
static void activate(void)
{
    /* The stock capture plan is FILM SIMULATION BKT; the virtual owner then
     * replaces its three frame developments with the slot settings. */
    if(!commit_bracket())return;
    ++FM_customSettingsBkt_driveActivations;
    FM_customSettingsBkt_driveChanged(1);
}
static void apply(const struct x70_menu_item *item,unsigned int index)
{(void)item;(void)index;activate();}
static const struct x70_menu_choices choices={count,label,current,apply,0};
/* The setting is available while the native DRIVE tree owns the cursor, so
 * its category is selectable there, and hidden in the shooting menu. */
static int drive_available(const struct x70_menu_item *item)
{(void)item;return x70_drive_active();}

/* A hidden shooting-menu row gives the DRIVE leaf a private setting identity
 * without adding a second visible shooting row. */
X70_MENU_ITEM(custom_settings_bkt_drive_item, VALUE)={
    .parent=&ui_shooting_menu_node,.key=0x1b1,
    .after=FM_PROJECTION_AFTER_film_simulation_bkt,.visible=drive_available,
    .label="CUSTOM SETTINGS BKT",.short_label="CUSTOM SETTINGS BKT",
    .dynamic_choices=&choices,.choice_capacity=1,.option_names=names
};

static void tile_value(unsigned int index,struct x70_menu_qtile_value *value)
{(void)index;value->primary=value->secondary=0;}
static int selected(void){return FM_customSettingsBkt_drive!=0;}
static void stock_selected(void)
{
    FM_customSettingsBkt_driveChanged(0);
}
static void request_stock(const struct fujimod_action *action,unsigned int key)
{
    FM_customSettingsBkt_driveChanged(0);
    x70_stock_action_native_ops.apply(action,key);
}

static void initialize(void)
{
    drive_mode.icon=x70_menu_artwork_icon(&custom_settings_bkt_drive_item,-1,X70_MENU_ICON);
    FM_customSettingsBkt_driveIcon=drive_mode.icon;
    drive_mode.label=FM_customSettingsBkt_driveLabel;
    drive_mode.lead_brackets=1;
    drive_mode.after=6;             /* stock FILM SIMULATION BKT row */
    drive_mode.setting=x70_menu_item_setting(&custom_settings_bkt_drive_item);
    drive_mode.first_key=1;
    drive_mode.count=1;
    drive_mode.plain=1;
    drive_mode.labels=labels;
    drive_mode.value_names=names;
    drive_mode.tile_value=tile_value;
    drive_mode.selected=selected;
    drive_mode.stock_selected=stock_selected;
    drive_mode.request_stock=request_stock;
    drive_mode.activate=activate;
    FM_customSettingsBkt_driveSetting=(int)drive_mode.setting;
    FM_customSettingsBkt_driveStatus=x70_drive_mode_register(&drive_mode);
    if(FM_customSettingsBkt_driveStatus)return;
    FM_customSettingsBkt_driveKey=x70_drive_virtual_key(&drive_mode);
}
FM_ON(FM_BootScreenOn, initialize);
