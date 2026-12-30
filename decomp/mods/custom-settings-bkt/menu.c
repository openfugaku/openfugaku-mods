/* CUSTOM SETTINGS BKT rows, laid out like the stock FILM SIMULATION BKT
 * page: CUSTOM 1 is the current settings, CUSTOM 2 and 3 pick a favorite
 * custom setting (C1..C7) from a choice popup, as FILM 1..3 pick a film.
 * The recipes tree already uses every page level the firmware has, so the
 * slot page cannot open it. */
#include "api.h"
#include "fm_event.h"
#include "fm_features.h"
#include "x70mod.h"
#include "x70_menu.h"
#include "fm_projection_keys.h"
#include "../recipes/recipes.h"
#include "film_sims.h"
#include "custom_settings_bkt.h"
#include "fm_action_declare.h"
#include "fm_menu_declare.h"
#include "fm_menu_declarations.h"
#include <string.h>

#define FILM_ICON 0xf069            /* FILM SIMULATION */
#define SHOOTING_ROW_KEY 0x1b0
#define SELECT_KEY (-1)             /* above every recipes_setting_page row */
#define FAVORITES 7
#define CHOICES (1+FAVORITES)       /* ---, then C1..C7 */

extern struct x70_menu_node ui_shooting_menu_node;
extern unsigned int FM_customSettingsBkt_driveIcon; /* the DRIVE row artwork */
extern const struct x70_menu_item recipes_setting_page;

static const struct recipes_file *slot_file(int slot)
{
    int index=FM_customSettingsBkt_slot(slot);
    return index>=0?recipes_catalog_file(index):0;
}
static int drive_active(const struct x70_menu_item *item)
{
    (void)item;
    return FM_customSettingsBkt_drive!=0;
}
static unsigned int film_icon(const struct recipes_file *file)
{
    int index=file&&file->film>=0?film_catalog_index(file->film):-1;
    return film_catalog_value_resource(index>=0?(unsigned int)index:0u);
}
static const char *none_text(const struct x70_menu_item *item)
{
    (void)item;
    return "---";
}

/* ---- CUSTOM 1 ------------------------------------------------------------ */

static int current_disabled(const struct x70_menu_item *item)
{
    (void)item;
    return recipes_current()<0;
}
static unsigned int current_value(const struct x70_menu_item *item)
{
    (void)item;
    return recipes_current()<0?0:film_icon(recipes_catalog_file(recipes_current()));
}
static int current_activate(const struct x70_menu_item *item,int event)
{
    (void)item;(void)event;
    if(recipes_current()<0)return 1;
    recipes_menu_setting(recipes_current());
    return -1;
}

/* ---- CUSTOM 2 and 3 ------------------------------------------------------ */

/* A slot row's record carries its place in the tree's list plus one: CUSTOM 1
 * is place 0, CUSTOM 2 and 3 are slots 1 and 2. */
static int slot_of(const struct x70_menu_item *item) { return (int)item->context-1; }
static const struct recipes_file *favorite(unsigned int index)
{
    int file=index>=1&&index<=FAVORITES?recipes_slot_file((int)index):-1;
    return file>=0?recipes_catalog_file(file):0;
}
/* A slot's choices, for its record and the declared action: ---, then the
 * favorites C1..C7. */
static const char *slot_choice_label(unsigned int index)
{
    static const char *const empty[FAVORITES]={"C1","C2","C3","C4","C5","C6","C7"};
    const struct recipes_file *file=favorite(index);
    if(!index||index>FAVORITES)return "---";
    return file&&file->name[0]?file->name:empty[index-1];
}
static int slot_choice_allowed(unsigned int index) { return !index||favorite(index)!=0; }
static int slot_choice_current(int slot)
{
    int chosen=FM_customSettingsBkt_slot(slot);
    unsigned int index;
    if(chosen<0)return 0;
    for(index=1;index<=FAVORITES;++index)
        if(recipes_slot_file((int)index)==chosen)return (int)index;
    return -1;
}
static void slot_choice_apply(int slot,unsigned int index)
{
    const struct recipes_file *file=favorite(index);
    if(!index)(void)FM_customSettingsBkt_remove(slot);
    else if(file)(void)FM_customSettingsBkt_assign(slot,file->file);
}

static unsigned int slot_count(const struct x70_menu_item *item)
{
    (void)item;
    return CHOICES;
}
static const char *slot_label(const struct x70_menu_item *item,unsigned int index)
{
    (void)item;
    return slot_choice_label(index);
}
static int slot_allowed(const struct x70_menu_item *item,unsigned int index)
{
    (void)item;
    return slot_choice_allowed(index);
}
static int slot_current(const struct x70_menu_item *item) { return slot_choice_current(slot_of(item)); }
static void slot_apply(const struct x70_menu_item *item,unsigned int index)
{
    slot_choice_apply(slot_of(item),index);
}
static const struct x70_menu_choices slot_choices={
    .count=slot_count,.label=slot_label,.current=slot_current,.apply=slot_apply,
    .allowed=slot_allowed
};
static unsigned int slot_value(const struct x70_menu_item *item)
{
    const struct recipes_file *file=slot_file(slot_of(item));
    return file?film_icon(file):0;
}

static const struct x70_menu_page slot_page_def={.title="CUSTOM SETTINGS BKT",.plain_rows=1};
X70_MENU_ITEM(custom_settings_bkt_page, PAGE)={.label="CUSTOM SETTINGS BKT",.page=&slot_page_def};
X70_MENU_ITEM(custom_settings_bkt_item, PAGE)={.parent=&ui_shooting_menu_node,.key=SHOOTING_ROW_KEY,
    .label="CUSTOM SETTINGS BKT",.after=FM_PROJECTION_AFTER_film_simulation_bkt,
    .open_page=&custom_settings_bkt_page,.visible=drive_active,
    .tree_node=FM_MENU_custom_settings_bkt};
X70_MENU_ITEM(custom_settings_bkt_current, PAGE)={.parent_item=&custom_settings_bkt_page,.key=0,
    .label="CUSTOM 1",.open_page=&recipes_setting_page,.disabled=current_disabled,
    .value_resource_fn=current_value,.value_text=none_text,.activate=current_activate,
    .context=1,.tree_node=FM_MENU_custom_settings_bkt__rows};
#define SLOT_ROW(slot,text) \
    X70_MENU_ITEM(custom_settings_bkt_slot##slot, VALUE)={ \
        .parent_item=&custom_settings_bkt_page,.key=(slot),.label=text,.context=(slot)+1, \
        .tree_node=FM_MENU_custom_settings_bkt__rows, \
        .dynamic_choices=&slot_choices,.choice_capacity=CHOICES, \
        .value_resource_fn=slot_value,.value_text=none_text}
SLOT_ROW(1,"CUSTOM 2"); SLOT_ROW(2,"CUSTOM 3");

/* ---- SELECT FOR BRACKETING on a custom setting page -------------------- */

static const char *const select_labels[FM_CUSTOM_SETTINGS_BKT_SLOTS]={"CUSTOM 2","CUSTOM 3"};
static unsigned int assign_count(const struct x70_menu_item *item)
{
    (void)item;
    return FM_CUSTOM_SETTINGS_BKT_SLOTS;
}
static const char *assign_label(const struct x70_menu_item *item,unsigned int index)
{
    (void)item;
    return index<FM_CUSTOM_SETTINGS_BKT_SLOTS?select_labels[index]:"";
}
static int assign_current(const struct x70_menu_item *item)
{
    (void)item;
    return -1;
}
/* Put the setting catalog file `setting` in bracket slot `index` + 1. */
static void assign_setting(int setting,unsigned int index)
{
    const struct recipes_file *file=recipes_catalog_file(setting);
    if(file&&index<FM_CUSTOM_SETTINGS_BKT_SLOTS)(void)FM_customSettingsBkt_assign((int)index+1,file->file);
}
static void assign_apply(const struct x70_menu_item *item,unsigned int index)
{
    (void)item;
    assign_setting(recipes_menu_setting_index(),index);
}
static const struct x70_menu_choices assign_choices={
    .count=assign_count,.label=assign_label,.current=assign_current,.apply=assign_apply
};
static int select_row_disabled(const struct x70_menu_item *item)
{
    (void)item;
    return !FM_customSettingsBkt_drive;
}
static unsigned int select_row_value(const struct x70_menu_item *item)
{
    (void)item;
    return FM_customSettingsBkt_drive?0:FM_customSettingsBkt_driveIcon;
}
X70_MENU_ITEM(custom_settings_bkt_select, VALUE)={.parent_item=&recipes_setting_page,.key=SELECT_KEY,
    .label="SELECT FOR BRACKETING",.icon_resource=FILM_ICON,
    .dynamic_choices=&assign_choices,.choice_capacity=FM_CUSTOM_SETTINGS_BKT_SLOTS,
    .disabled=select_row_disabled,.value_resource_fn=select_row_value};

/* ---- the menu tree ----------------------------------------------------- */

/* The list's handles: a row's place plus one, as its record's context. A row
 * of a custom setting's page under CUSTOM 1 has the handle recipes gives it,
 * 0x100 and above (Recipes_settingRowItem). */
enum { ROW_CURRENT=1, ROW_SLOT, ROW_RECIPES=0x100 };

static void row_text(struct FM_Text *out,const char *text)
{
    unsigned int n=0;
    while(text[n]&&n+1<sizeof out->utf8)++n;
    if(text[n])while(n&&((unsigned char)text[n]&0xc0u)==0x80u)--n;
    memcpy(out->utf8,text,n);
    out->utf8[n]=0;
}
static void row_artwork(struct FM_Text *out,unsigned int resource)
{
    out->utf8[0]=0;
    out->resource=resource;
    if(!resource)row_text(out,"---");
}

int CustomSettingsBkt_rowCount(uint32_t parent)
{
    if(!parent)return 1+FM_CUSTOM_SETTINGS_BKT_SLOTS;
    if(parent>=ROW_RECIPES)return Recipes_settingRowCount(parent);
    if(parent!=ROW_CURRENT||recipes_current()<0)return 0;
    return Recipes_settingRowCount(Recipes_settingPage(recipes_current()));
}
uint32_t CustomSettingsBkt_rowItem(uint32_t parent,int index)
{
    if(index<0)return 0;
    if(!parent)return index<=FM_CUSTOM_SETTINGS_BKT_SLOTS?ROW_CURRENT+(uint32_t)index:0;
    if(parent>=ROW_RECIPES)return Recipes_settingRowItem(parent,index);
    if(parent!=ROW_CURRENT||recipes_current()<0)return 0;
    return Recipes_settingRowItem(Recipes_settingPage(recipes_current()),index);
}
uint32_t CustomSettingsBkt_rowParent(uint32_t item)
{
    uint32_t parent;
    if(item<ROW_RECIPES)return 0;
    parent=Recipes_settingRowParent(item);
    return parent==Recipes_settingPage(Recipes_rowSetting(item))?ROW_CURRENT:parent;
}
void CustomSettingsBkt_rowNode(uint32_t item,struct FM_MenuNode *out)
{
    int slot;
    if(item>=ROW_RECIPES){Recipes_rowNode(item,out);return;}
    out->status=FM_MenuStatus_ENABLED;
    if(item==ROW_CURRENT){
        /* The current settings' page, as recipes shows it. */
        out->kind=FM_MenuKind_PAGE;
        row_text(&out->label,FM_N("CUSTOM 1"));
        row_artwork(&out->value,recipes_current()<0?0:film_icon(recipes_catalog_file(recipes_current())));
        if(recipes_current()<0)out->status=FM_MenuStatus_DISABLED;
        return;
    }
    slot=(int)item-ROW_SLOT+1;
    out->kind=FM_MenuKind_VALUE;
    out->action=FM_ACTION_custom_settings_bkt_slot;
    row_text(&out->label,slot==1?FM_N("CUSTOM 2"):FM_N("CUSTOM 3"));
    row_artwork(&out->value,slot_file(slot)?film_icon(slot_file(slot)):0);
}

/* CUSTOM 2 and 3: the slot's choices, through the functions its record uses. */
static int tree_slot(uint32_t item) { return (int)item-ROW_SLOT+1; }
static int slot_read(uint32_t item) { return slot_choice_current(tree_slot(item)); }
static int slot_tree_count(uint32_t item) { (void)item; return CHOICES; }
static void slot_option(uint32_t item,int index,struct FM_ActionOption *out)
{
    (void)item;
    out->key=(uint32_t)index;
    out->allowed=slot_choice_allowed((unsigned int)index);
    row_text(&out->caption,slot_choice_label((unsigned int)index));
}
static enum FM_Result slot_write(uint32_t item,int index)
{
    if(index<0||index>=CHOICES||!slot_choice_allowed((unsigned int)index))return FM_Result_REJECTED;
    slot_choice_apply(tree_slot(item),(unsigned int)index);
    return FM_Result_DONE;
}
FM_ACTION(custom_settings_bkt_slot, .label = "CUSTOM", .read = slot_read, .write = slot_write,
          .count = slot_tree_count, .option = slot_option, .option_limit = CHOICES);

/* SELECT FOR BRACKETING on a custom setting's page: recipes lists it among
 * other mods' rows there, for the setting the row names. */
static int select_read(uint32_t item) { (void)item; return -1; }
static int select_count(uint32_t item) { (void)item; return FM_CUSTOM_SETTINGS_BKT_SLOTS; }
static void select_option(uint32_t item,int index,struct FM_ActionOption *out)
{
    (void)item;
    out->key=(uint32_t)index;
    out->allowed=1;
    row_text(&out->caption,(unsigned int)index<FM_CUSTOM_SETTINGS_BKT_SLOTS?select_labels[index]:"");
}
static enum FM_Result select_write(uint32_t item,int index)
{
    if(index<0||index>=FM_CUSTOM_SETTINGS_BKT_SLOTS)return FM_Result_REJECTED;
    assign_setting(Recipes_rowSetting(item),(unsigned int)index);
    return FM_Result_DONE;
}
static int select_enabled(uint32_t item) { (void)item; return FM_customSettingsBkt_drive!=0; }
FM_ACTION(custom_settings_bkt_select, .label = "SELECT FOR BRACKETING", .read = select_read,
          .write = select_write, .count = select_count, .option = select_option,
          .option_limit = FM_CUSTOM_SETTINGS_BKT_SLOTS, .enabled = select_enabled);

static int select_available(void) { return FM_customSettingsBkt_drive?1:2; }
static unsigned int select_resource(void) { return FM_customSettingsBkt_driveIcon; }
static const struct recipes_page_action select_action={
    .label="SELECT FOR BRACKETING",.icon=FILM_ICON,.value_resource=select_resource,
    .available=select_available,.tree_action=FM_ACTION_custom_settings_bkt_select
};
static void register_rows(void) { (void)recipes_page_action_register(&select_action); }
FM_ON(FM_BootBackground,register_rows);

/* Confirmations and name entry on a setting's rows are lib/menu's, shown over
 * a page it presents: the list presents the record's page while it is open. */
void CustomSettingsBkt_enter(void) { (void)x70_menu_page_present(&custom_settings_bkt_item); }
void CustomSettingsBkt_leave(void) { (void)x70_menu_page_present_end(&custom_settings_bkt_item); }
enum FM_MenuStatus CustomSettingsBkt_status(void)
{
    return FM_customSettingsBkt_drive?FM_MenuStatus_ENABLED:FM_MenuStatus_HIDDEN;
}

FM_MENU(custom_settings_bkt,
    PAGE("CUSTOM SETTINGS BKT", STATUS(CustomSettingsBkt_status),
         ENTER(CustomSettingsBkt_enter), LEAVE(CustomSettingsBkt_leave),
        ROWS(CustomSettingsBkt_rowCount, CustomSettingsBkt_rowNode, CustomSettingsBkt_rowItem,
             CustomSettingsBkt_rowParent, RECORD(custom_settings_bkt_current),
             RECORD(custom_settings_bkt_slot1), RECORD(custom_settings_bkt_slot2))));
FM_MENU_ATTACH(custom_settings_bkt, AFTER(film_simulation_bkt), RECORD(custom_settings_bkt_item));

FM_FEATURE("CUSTOM SETTINGS BKT");
