/* Conformance icon rows: callback vectors and stock art in the same panes. */
#include "fm_event.h"
#include "x70_menu.h"
/* Target compiler offsets for the declaration check; no host ABI guesses. */
const unsigned int menu_icon_item_layout[] __attribute__((used)) = {
    sizeof(struct x70_menu_item),
    __builtin_offsetof(struct x70_menu_item, icon),
    __builtin_offsetof(struct x70_menu_item, icon_bitmaps),
    __builtin_offsetof(struct x70_menu_item, choice_icon),
    __builtin_offsetof(struct x70_menu_item, choice_bitmaps),
    __builtin_offsetof(struct x70_bitmap_rect_icon, capacity),
    __builtin_offsetof(struct x70_bitmap_rect_icon, used),
    __builtin_offsetof(struct x70_bitmap_rect_icon, error),
};
const unsigned int *volatile menu_icon_fixture_layout;
extern struct x70_menu_node ui_shooting_menu_node;
extern struct x70_menu_binding x70_menu_shooting;
unsigned int x70_menu_internal_text_resource(const struct x70_menu_item *,int,unsigned int,int);
static const struct x70_setting_choice choices[] = {{"CALLBACK",0},{"STOCK",1},{0,0}};
static int value;
volatile int menu_icon_choice_selected;
static void plate(int x, int y, int selected)
{
    x70_menu_icon_fill(x+1,y,x+34,y,selected,0);
    x70_menu_icon_fill(x,y+1,x+35,y+28,selected,0);
    x70_menu_icon_fill(x+1,y+29,x+34,y+29,selected,0);
    x70_menu_icon_fill(x+9,y+12,x+27,y+17,selected,1);
    x70_menu_icon_fill(x+15,y+6,x+20,y+23,selected,1);
}
static void row_icon(int y,int selected) { plate(105,y-1,selected); }
static void choice_icon(const struct x70_menu_item *item,unsigned int index,int x,int y,int selected)
{ (void)item;(void)index;menu_icon_choice_selected=selected;plate(x,y,selected); }
X70_MENU_ITEM(callback_icon_list, VALUE) = {
    .parent=&ui_shooting_menu_node,.key=0x1f0,.label="CALLBACK ICONS",
    .icon=row_icon,.icon_bitmaps=X70_BITMAP_RECTANGLES(1,5),
    .choices=choices,.value=&value,.choice_icon=choice_icon,.choice_bitmaps=X70_BITMAP_RECTANGLES(2,5)
};
static unsigned int dynamic_count(const struct x70_menu_item *item) { (void)item;return 2; }
static const char *dynamic_label(const struct x70_menu_item *item,unsigned int index)
{ (void)item;return choices[index].name; }
static int dynamic_current(const struct x70_menu_item *item) { (void)item;return 0; }
static void dynamic_apply(const struct x70_menu_item *item,unsigned int index) { (void)item;(void)index; }
static int dynamic_allowed(const struct x70_menu_item *item,unsigned int index)
{ (void)item;return index==0; }
static const struct x70_menu_choices dynamic_choices = {
    .count=dynamic_count,.label=dynamic_label,.current=dynamic_current,.apply=dynamic_apply,.allowed=dynamic_allowed
};
X70_MENU_ITEM(callback_icon_dimmed, VALUE) = {
    .parent=&ui_shooting_menu_node,.key=0x1f1,.label="DIMMED ICONS",
    .dynamic_choices=&dynamic_choices,.choice_capacity=2,
    .choice_icon=choice_icon,.choice_bitmaps=X70_BITMAP_RECTANGLES(2,5)
};
static const struct x70_menu_page card = {.title="ICON CARD"};
X70_MENU_ITEM(callback_icon_card, PAGE) = {
    .parent=&ui_shooting_menu_node,.key=0x1f3,.label="ICON CARD",.page=&card,
    .icon_resource=X70_STOCK_ICON_FILM_PROVIA
};
X70_MENU_ITEM(callback_icon_card_custom, INFO) = {
    .parent_item=&callback_icon_card,.key=1,.label="CALLBACK ICON",
    .icon=row_icon,.icon_bitmaps=X70_BITMAP_RECTANGLES(1,5)
};
X70_MENU_ITEM(callback_icon_card_stock, INFO) = {
    .parent_item=&callback_icon_card,.key=2,.label="STOCK ICON",
    .icon_resource=X70_STOCK_ICON_FILM_PROVIA
};
static struct x70_bitmap_text_icon stock_choice;
static void init(void)
{
    struct x70_menu_node *node;
    menu_icon_fixture_layout=menu_icon_item_layout;
    x70_menu_bind(&x70_menu_shooting);
    node=x70_menu_item_node(&callback_icon_list);
    if (!node) return;
    stock_choice.text_id=x70_menu_internal_text_resource(&callback_icon_list,1,0,49);
    stock_choice.bitmap_id=X70_STOCK_ICON_FILM_PROVIA;stock_choice.indent=49;
    x70_bitmap_text_icon_register(&stock_choice);
}
FM_ON(FM_BootSettings, init);
