/* Tests only. No stock setting writes, storage, timers or late init. */
#include "x70mod.h"
#include "fm_event.h"
#include "api.h"
#include "x70_menu.h"
#include "x70_dialog.h"
#include "x70_text.h"

extern struct x70_menu_node ui_shooting_menu_node, ui_setup_menu_node;
extern struct x70_menu_node ui_edit_custom_setting_node, ui_select_custom_setting_node;
extern const struct x70_menu_item cf_card, cf_event;
X70_SHARED int cf_value = 1;
X70_SHARED unsigned int cf_applies, cf_actions, cf_exits;
X70_SHARED unsigned int cf_current[4] = {47,47,47,47};
static char names[48][16];
static const char *const option_names[] = { "OFF", "ON", "AUTO" };
static const struct x70_setting_choice options[] = {{"OFF",0},{"ON",1},{"AUTO",2},{0,0}};
static unsigned int count(const struct x70_menu_item *item) { (void)item; return 48; }
static const char *name(const struct x70_menu_item *item, unsigned int index) { (void)item; return names[index]; }
static int current(const struct x70_menu_item *item) { return READ(cf_current[item->key-2]); }
static void apply(const struct x70_menu_item *item, unsigned int index)
{
    WRITE(cf_current[item->key-2],index); ++cf_applies;
}
static const struct x70_menu_choices dynamic = {count,name,current,apply};
static int visible(const struct x70_menu_item *item)
{
    return x70_menu_page_context() != 7 || item->key < 2;
}
static const char *title(const struct x70_menu_item *item)
{
    (void)item; return x70_menu_page_context() == 7 ? "CUSTOM 7" : "CUSTOM 1";
}
static const char *value(const struct x70_menu_item *item) { (void)item; return "AUTO3"; }
static int action(const struct x70_menu_item *item, int event)
{
    (void)item; (void)event; ++cf_actions; return 1;
}
static void done(int ok) { (void)ok; ++cf_actions; }
static int confirm(const struct x70_menu_item *item, int event)
{
    (void)item; (void)event;
    return x70_dialog_confirm2("RESET", "SHOOTING MENU RESET OK?", "", done);
}
static int notice(const struct x70_menu_item *item, int event)
{
    (void)item; (void)event; return x70_dialog_message("NO CARD");
}
static int input(const struct x70_menu_item *item, unsigned int key, unsigned int phase)
{
    (void)item; return x70_dialog_input(key,phase);
}
static int inactive(const struct x70_menu_item *item, int event)
{
    (void)item; if (event == X70_MENU_INACTIVE) x70_dialog_cancel(); return -1;
}
static const struct x70_menu_page card = { .title_text=title };
X70_MENU_ITEM(cf_card, PAGE) = { .label="C1", .page=&card,
    .event=inactive, .input=input };
X70_MENU_ITEM(cf_open, PAGE) = { .parent=&ui_edit_custom_setting_node, .key=0,
    .label="C1", .open_page=&cf_card, .context=1 };
#define EDIT_SLOT(n,k) X70_MENU_ITEM(cf_edit_slot_##n, PAGE) = { \
    .parent=&ui_edit_custom_setting_node, .key=k, .label="C" #n, \
    .open_page=&cf_card, .context=n }
EDIT_SLOT(2,1);
EDIT_SLOT(3,2);
EDIT_SLOT(4,3);
EDIT_SLOT(5,4);
EDIT_SLOT(6,5);
X70_MENU_ITEM(cf_empty, PAGE) = { .parent=&ui_edit_custom_setting_node, .key=6,
    .label="C7", .open_page=&cf_card, .context=7 };
X70_MENU_ITEM(cf_select, COMMAND) = { .parent=&ui_select_custom_setting_node, .key=0,
    .label="C1", .activate=action };
#define SELECT_SLOT(n,k) X70_MENU_ITEM(cf_select_slot_##n, COMMAND) = { \
    .parent=&ui_select_custom_setting_node, .key=k, .label="C" #n, .activate=action }
SELECT_SLOT(2,1);
SELECT_SLOT(3,2);
SELECT_SLOT(4,3);
SELECT_SLOT(5,4);
SELECT_SLOT(6,5);
SELECT_SLOT(7,6);
X70_MENU_ITEM(cf_save, COMMAND) = { .parent_item=&cf_card, .key=0,
    .label="SAVE CURRENT SETTINGS", .icon_resource=0x521, .activate=action, .visible=visible };
/* Identical ISO name, with a native bitmap value: keep these text pixels
 * in the comparison with stock C1's ISO row, including icon/name advance. */
X70_MENU_ITEM(cf_iso, VALUE) = { .parent_item=&cf_card, .key=1,
    .label="ISO", .icon_resource=0x9e9, .value=&cf_value, .choices=options, .choice_labels=option_names,
    .value_text=value, .visible=visible };
#define DYNAMIC(n,k) X70_MENU_ITEM(cf_dynamic_##n, VALUE) = { .parent_item=&cf_card, \
    .key=k, .label="DYNAMIC LIST " #n, .dynamic_choices=&dynamic, .visible=visible, .choice_capacity=48 }
DYNAMIC(0,2);
#ifdef CF_POOL_STRESS
/* Stay within the two-large-list limit: two 48-entry dynamic lists plus
 * three ordinary 16-entry lists exceed a never-recycled 160-entry pool. */
static const struct x70_setting_choice pool_options[] = {
    {"ROW 01",0},{"ROW 02",1},{"ROW 03",2},{"ROW 04",3},
    {"ROW 05",4},{"ROW 06",5},{"ROW 07",6},{"ROW 08",7},
    {"ROW 09",8},{"ROW 10",9},{"ROW 11",10},{"ROW 12",11},
    {"ROW 13",12},{"ROW 14",13},{"ROW 15",14},{"ROW 16",15},{0,0}
};
#define POOL_STATIC(n,k) X70_MENU_ITEM(cf_pool_##n, VALUE) = { .parent_item=&cf_card, .key=k, \
    .label="OTHER LIST " #n, .value=&cf_value, .choices=pool_options, .visible=visible }
DYNAMIC(1,3); POOL_STATIC(2,4); POOL_STATIC(3,5);
#else
#define FILL(n,k) X70_MENU_ITEM(cf_fill_##n, COMMAND) = { .parent_item=&cf_card, .key=k, \
    .label="DYNAMIC RANGE", .activate=action, .visible=visible }
FILL(1,3); FILL(2,4); FILL(3,5);
#endif
X70_MENU_ITEM(cf_confirm, COMMAND) = { .parent_item=&cf_card, .key=6,
    .label="RESET", .activate=confirm, .visible=visible };
X70_MENU_ITEM(cf_notice, COMMAND) = { .parent_item=&cf_card, .key=7,
    .label="NO CARD", .activate=notice, .visible=visible };
X70_MENU_ITEM(cf_long, INFO) = { .parent_item=&cf_card, .key=8,
    .label="ISO WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW", .visible=visible };
X70_MENU_ITEM(cf_text, INFO) = { .parent_item=&cf_card, .key=9,
    .label="ISO", .value_text=value, .visible=visible };
X70_MENU_ITEM(cf_film, INFO) = { .parent_item=&cf_card, .key=10,
    .label="FILM SIMULATION", .visible=visible,
#ifdef CF_POOL_STRESS
    .value=&cf_value, .choices=pool_options,
#endif
};
X70_MENU_ITEM(cf_wb, INFO) = { .parent_item=&cf_card, .key=11,
    .label="WHITE BALANCE", .visible=visible };
X70_MENU_ITEM(cf_nr, INFO) = { .parent_item=&cf_card, .key=12,
    .label="NOISE REDUCTION", .visible=visible };
X70_MENU_ITEM(cf_list, VALUE) = { .parent=&ui_setup_menu_node, .key=0x101,
    .label="TIME DIFFERENCE", .value=&cf_value, .choices=options, .choice_labels=option_names };
/* Reproduce film_editor.c's legacy leave() exactly: ascend 0x11, without
 * an extra page-return packet. The walker then presses BACK on the parent. */
static int event_input(const struct x70_menu_item *item, unsigned int key, unsigned int phase)
{
    if (phase != 0) return 1;
    if (key == 4 || key == 9) {
        ++cf_exits;
        menu_cursor_dispatch_and_refresh(0x11,x70_menu_item_node(item)->index_0,0x17,0);
    }
    return 1;
}
static const struct x70_menu_page event_card = {.title="FILM EDITOR"};
X70_MENU_ITEM(cf_event, PAGE) = { .parent=&ui_shooting_menu_node, .key=0x110,
    .label="FILM EDITOR", .page=&event_card, .event=inactive, .input=event_input };
X70_MENU_ITEM(cf_event_home, INFO) = {.parent_item=&cf_event,.key=0,.label="HOME"};
static void init(void)
{
    unsigned int i;
    for (i=0;i<48;++i) {
        names[i][0]='R'; names[i][1]='E'; names[i][2]='C'; names[i][3]='I';
        names[i][4]='P'; names[i][5]='E'; names[i][6]=' ';
        names[i][7]='0'+(i+1)/10; names[i][8]='0'+(i+1)%10; names[i][9]=0;
    }
}
FM_ON(FM_BootSettings, init);
