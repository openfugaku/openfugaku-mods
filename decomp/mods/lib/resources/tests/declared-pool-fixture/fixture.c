#include "fm_event.h"
#include "x70_menu.h"
#ifndef POOL_DECLARED_MAX
#define POOL_DECLARED_MAX 48
#endif
static struct x70_menu_node pool_decl_root = {.index_0=1};
static struct x70_menu_child children[25];
static struct x70_menu_record records[24];
static const struct x70_menu_item *items[24];
static struct x70_menu_binding binding = {.node=&pool_decl_root,.children=children,.records=records,
    .capacity=24,.items=items,.ui_modes=1u<<3};
static unsigned int live_count=1;
static unsigned int count(const struct x70_menu_item *item) { (void)item;return live_count; }
static const char *label(const struct x70_menu_item *item,unsigned int index) { (void)item;(void)index;return "CHOICE"; }
static const struct x70_menu_choices dynamic = {.count=count,.label=label};
#define OPTION(n) {#n,n}
static const struct x70_setting_choice choices[] = {
    OPTION(0),OPTION(1),OPTION(2),OPTION(3),OPTION(4),OPTION(5),OPTION(6),OPTION(7),
    OPTION(8),OPTION(9),OPTION(10),OPTION(11),OPTION(12),OPTION(13),OPTION(14),OPTION(15),{0,0}
};
/* Use separate declarations to keep the dynamic bound explicit. */
X70_MENU_ITEM(pool_decl_dynamic_0, VALUE) = {.parent=&pool_decl_root,.key=0x100,
    .label="DYNAMIC 0",.dynamic_choices=&dynamic,.choice_capacity=POOL_DECLARED_MAX};
X70_MENU_ITEM(pool_decl_dynamic_1, VALUE) = {.parent=&pool_decl_root,.key=0x101,
    .label="DYNAMIC 1",.dynamic_choices=&dynamic,.choice_capacity=POOL_DECLARED_MAX};
#define STATIC(n) X70_MENU_ITEM(pool_decl_static_##n, VALUE) = {.parent=&pool_decl_root,.key=0x102+n,.label="STATIC " #n,.choices=choices}
STATIC(0);STATIC(1);STATIC(2);
static const struct x70_menu_page page = {.title="ALIAS CARD"};
X70_MENU_ITEM(pool_decl_card, PAGE) = {.label="CARD",.page=&page};
X70_MENU_ITEM(pool_decl_row, INFO) = {.parent_item=&pool_decl_card,.key=1,.label="ROW"};
#define ALIAS(n) X70_MENU_ITEM(pool_decl_alias_##n, PAGE) = {.parent=&pool_decl_root,.key=0x200+n,.label="ALIAS " #n,.open_page=&pool_decl_card}
ALIAS(0);ALIAS(1);ALIAS(2);ALIAS(3);ALIAS(4);ALIAS(5);ALIAS(6);ALIAS(7);
ALIAS(8);ALIAS(9);ALIAS(10);ALIAS(11);ALIAS(12);ALIAS(13);ALIAS(14);ALIAS(15);
static volatile unsigned int keep;
void pool_decl_set_count(unsigned int value) { live_count=value; }
static void init(void) { keep=(unsigned int)&pool_decl_set_count;x70_menu_bind(&binding); }
FM_ON(FM_BootSettings, init);
