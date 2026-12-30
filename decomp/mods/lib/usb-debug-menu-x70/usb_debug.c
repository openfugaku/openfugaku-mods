/* The existing X70-compatible frontend, selected only for its verified targets. */
#include "api.h"
#include "x70_menu.h"
#include "fm_usb_debug.h"

#if defined(XPP_TARGET) || defined(XP4_TARGET)
extern const struct x70_menu_item dev_tools_item;
static unsigned int debug_count(const struct x70_menu_item *item) { (void)item; return 2; }
static const char *debug_label(const struct x70_menu_item *item, unsigned int index) {
    (void)item; return index ? "ON" : "OFF";
}
static int debug_current(const struct x70_menu_item *item) {
    (void)item; return FM_UsbDebug_read() != 0;
}
static void debug_apply(const struct x70_menu_item *item, unsigned int index) {
    (void)item;
    if (index < 2) {
        FM_UsbDebug_apply(index != 0);
        x70_menu_redraw();
    }
}
static const struct x70_menu_choices debug_choices = {
    .count = debug_count, .label = debug_label, .current = debug_current, .apply = debug_apply,
};
X70_MENU_ITEM(usb_debug_item, VALUE) = {
    .parent_item = &dev_tools_item, .key = 0,
    .label = "USB DEBUGGING", .dynamic_choices = &debug_choices, .choice_capacity = 2,
};
#else
#include "fm_action_declare.h"
#include "fm_menu_declare.h"

static const struct FM_ActionChoiceDeclaration debug_choices[] = {{"OFF", 0}, {"ON", 1}};
static int debug_read(uint32_t item)
{
    (void)item;
    return FM_UsbDebug_read() != 0;
}
static enum FM_Result debug_write(uint32_t item, int value)
{
    (void)item;
    FM_UsbDebug_apply(value != 0);
    return FM_Result_DONE;
}
FM_ACTION(usb_debug, .label = "USB DEBUGGING", .read = debug_read, .write = debug_write,
          FM_CHOICES(debug_choices));
FM_MENU(usb_debug, VALUE(usb_debug));
/* ORDER 0 is the row's old key on the DEVTOOLS page. */
FM_MENU_ATTACH(usb_debug, IN(dev_tools), ORDER(0));
#endif
