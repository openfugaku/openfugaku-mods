#include "x70mod.h"
#include "fm_event.h"
#include "api.h"
#include "x70_menu.h"
extern struct x70_menu_node ui_shooting_menu_node;
X70_SHARED unsigned int presentation_values[3], presentation_entries, presentation_hidden, presentation_inactive;
static unsigned int count(const struct x70_menu_item *item) { (void)item; return 4; }
static const char *label(const struct x70_menu_item *item, unsigned int index)
{ static const char *const labels[] = {"ZERO", "ONE", "TWO", "THREE"}; (void)item; return labels[index]; }
static int current(const struct x70_menu_item *item)
{ (void)item; return presentation_values[x70_menu_page_context()]; }
static void apply(const struct x70_menu_item *item, unsigned int index)
{ (void)item; presentation_values[x70_menu_page_context()] = index; }
static const struct x70_menu_choices choices = {count, label, current, apply};
static int visible(const struct x70_menu_item *item)
{ return !item->key || !(presentation_hidden & (1u << x70_menu_page_context())); }
static int enter(const struct x70_menu_item *item, int event)
{ if (event == 0x10) presentation_entries |= 1u << item->context; return -1; }
static int page_event(const struct x70_menu_item *item, int event)
{ (void)item; if (event == X70_MENU_INACTIVE) ++presentation_inactive; return -1; }
static void native_draw(const struct x70_menu_item *item) { (void)item; }
static const struct x70_menu_page page = {.title = "PRESENTED"};
X70_MENU_ITEM(presented_page, PAGE) = {.label = "PRESENTED", .page = &page, .event = page_event};
X70_MENU_ITEM(presented_first, PAGE) = {.parent = &ui_shooting_menu_node, .key = 0x100,
    .label = "FIRST", .open_page = &presented_page, .context = 1, .activate = enter};
X70_MENU_ITEM(presented_second, PAGE) = {.parent = &ui_shooting_menu_node, .key = 0x101,
    .label = "SECOND", .open_page = &presented_page, .context = 2, .activate = enter};
X70_MENU_ITEM(presented_choice, VALUE) = {.parent_item = &presented_page, .key = 0,
    .label = "CHOICE", .dynamic_choices = &choices, .choice_capacity = 4, .visible = visible};
X70_MENU_ITEM(presented_detail, INFO) = {.parent_item = &presented_page, .key = 1, .label = "DETAIL", .visible = visible};
X70_MENU_ITEM(native_page, PAGE) = {.parent = &ui_shooting_menu_node, .key = 0x102,
    .label = "NATIVE", .page = &page, .draw = native_draw};
X70_MENU_ITEM(native_detail, INFO) = {.parent_item = &native_page, .key = 0, .label = "DETAIL"};
void presentation_apply(unsigned int index) { apply(&presented_choice, index); x70_menu_refresh(); }
void presentation_hide(void) { presentation_hidden |= 1u << x70_menu_page_context(); x70_menu_refresh(); }
int presentation_detail_visible(void) { return visible(&presented_detail); }
X70_SHARED const void *volatile presentation_api[] = {x70_menu_page_presentable, x70_menu_page_present, x70_menu_page_present_end, x70_menu_page_presentation_generation, x70_menu_page_opener, x70_menu_page_context, presentation_apply, presentation_hide, presentation_detail_visible, x70_menu_activate, x70_menu_page_present_focus, x70_menu_page_focus};
static void FM_Presentation_testInit(void) { (void)presentation_api[0]; }
FM_ON(FM_BootSettings, FM_Presentation_testInit);
