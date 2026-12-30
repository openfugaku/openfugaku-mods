/* The declared ceiling fits; the live callback deliberately refuses enrollment. */
#include "x70_menu.h"
extern struct x70_menu_node ui_shooting_menu_node;
static unsigned int count(const struct x70_menu_item *item) { (void)item; return 2; }
static const char *label(const struct x70_menu_item *item, unsigned int index)
{ (void)item; (void)index; return "VALUE"; }
static void apply(const struct x70_menu_item *item, unsigned int index) { (void)item; (void)index; }
static const struct xpp_menu_choices choices = {.count=count, .label=label, .apply=apply};
X70_MENU_ITEM(refused_item, GROUP) = {
    .parent=&ui_shooting_menu_node, .key=1, .label="REFUSED", .heading=1,
    .dynamic_choices=&choices, .choice_capacity=1,
};
