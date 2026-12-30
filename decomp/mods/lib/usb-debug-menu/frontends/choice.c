/* USB DEBUGGING in MOD SETTINGS. The XP5 writer changes the running configuration
 * only: nothing is saved to flash, so the choice lasts until power-off. */
#include "fm_action_declare.h"
#include "fm_menu_declare.h"
#include "fm_usb_debug.h"

static const struct FM_ActionChoiceDeclaration debug_choices[] = {{"OFF", 0, 0, "off"}, {"ON", 1, 0, "on"}};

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
FM_MENU_ATTACH(usb_debug, IN(fujimod_page), ORDER(500));
