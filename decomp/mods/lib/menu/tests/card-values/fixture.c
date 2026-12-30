#include "x70mod.h"
#include "fm_event.h"
#include "x70_menu.h"
extern struct x70_menu_node ui_edit_custom_setting_node, ui_select_custom_setting_node;
extern const struct x70_menu_item cf_card;
static const struct x70_menu_page page = { "CARD VALUES" };
static int action(const struct x70_menu_item *item, int event)
{
    (void)item; (void)event; return 1;
}
static const char *context_value(const struct x70_menu_item *item)
{
    (void)item;
    return x70_menu_page_context() == 7 ? "C7 VALUE" : "C1 VALUE";
}
X70_SHARED unsigned int cv_resource;
static unsigned int current_resource(const struct x70_menu_item *item)
{
    (void)item; return READ(cv_resource);
}
static const struct x70_setting_choice choices[] = {
    { "OFF", 1 }, { "ON", 7 }, { 0, 0 }
};
static const char * const names[] = { "OFF", "ON", 0 };
X70_SHARED int cv_current = 7;
X70_MENU_ITEM(cf_card, PAGE) = { .label="CARD VALUES", .page=&page };
X70_MENU_ITEM(cv_first, PAGE) = { .parent=&ui_edit_custom_setting_node, .key=0,
    .label="C1", .open_page=&cf_card, .context=1 };
#define EDIT_SLOT(n,k) X70_MENU_ITEM(cv_edit_slot_##n, PAGE) = { \
    .parent=&ui_edit_custom_setting_node, .key=k, .label="C" #n, \
    .open_page=&cf_card, .context=n }
EDIT_SLOT(2,1);
EDIT_SLOT(3,2);
EDIT_SLOT(4,3);
EDIT_SLOT(5,4);
EDIT_SLOT(6,5);
X70_MENU_ITEM(cv_seventh, PAGE) = { .parent=&ui_edit_custom_setting_node, .key=6,
    .label="C7", .open_page=&cf_card, .context=7 };
X70_MENU_ITEM(cv_action, COMMAND) = { .parent_item=&cf_card, .key=0,
    .label="ACTION", .activate=action };
X70_MENU_ITEM(cv_select, COMMAND) = { .parent=&ui_select_custom_setting_node, .key=0,
    .label="C1", .activate=action };
#define SELECT_SLOT(n,k) X70_MENU_ITEM(cv_select_slot_##n, COMMAND) = { \
    .parent=&ui_select_custom_setting_node, .key=k, .label="C" #n, .activate=action }
SELECT_SLOT(2,1);
SELECT_SLOT(3,2);
SELECT_SLOT(4,3);
SELECT_SLOT(5,4);
SELECT_SLOT(6,5);
SELECT_SLOT(7,6);
X70_MENU_ITEM(cv_readonly, INFO) = { .parent_item=&cf_card, .key=1,
    .label="READ ONLY", .value_text=context_value, .value_resource_fn=current_resource };
X70_MENU_ITEM(cv_choice, VALUE) = { .parent_item=&cf_card, .key=2,
    .label="CHOICE", .value=&cv_current, .choices=choices, .choice_labels=names };

void cv_set_resource(unsigned int resource) { WRITE(cv_resource, resource); }
static volatile unsigned int exported;
static const unsigned int exports[] = { (unsigned int)&cv_set_resource };
static void keep_values(void) { exported=exports[0]; }
FM_ON(FM_BootSettings, keep_values);
