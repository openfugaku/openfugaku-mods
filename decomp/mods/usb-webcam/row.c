/* The USB WEBCAM row, after CONNECTION MODE in stock's CONNECTION SETTING list
 * of the SET UP menu: OFF and ON. It is the one switch: ON also makes the next cable
 * plug the connection a webcam needs, whatever CONNECTION MODE is set to.
 * The row has no settings section, so it is OFF at every power-on. Applying
 * a choice changes what the next cable plug does; a connection that is up
 * stays what it is. */
#include "fm_event.h"
#include "usb_webcam.h"

#define USB_WEBCAM_LABEL "USB WEBCAM"
#define USB_WEBCAM_HELP \
    "ON: the camera is a USB webcam (video only) when the USB cable is plugged in, whatever CONNECTION MODE " \
    "is set to. CONNECTION MODE keeps your choice. Unplug and plug the cable after changing this. " \
    "OFF after power-off."
enum { CHOICES = 2 };

#ifdef A7_CARD_TARGET
/* The Cortex-A7 card builds declare a row as a native menu record. Stock
 * disables CONNECTION MODE while a cable is in; this row stays usable. */
#include "x70_menu.h"

static unsigned int row_count(const struct x70_menu_item *item)
{
    (void)item;
    return CHOICES;
}

static const char *row_label(const struct x70_menu_item *item, unsigned int index)
{
    (void)item;
    return index ? "ON" : "OFF";
}

static int row_current(const struct x70_menu_item *item)
{
    (void)item;
    return FM_UsbWebcam_row();
}

static void row_apply(const struct x70_menu_item *item, unsigned int index)
{
    (void)item;
    if (index < CHOICES) {
        FM_UsbWebcam_setRow((int)index);
        x70_menu_redraw();
    }
}

static const struct x70_menu_choices row_choices = {
    .count = row_count, .label = row_label, .current = row_current, .apply = row_apply,
};
X70_MENU_ITEM(usb_webcam_item, VALUE) = {
    .parent = &xpp_menu_connection_node, .setup_after_key = XPP_MENU_AFTER_CONNECTION_MODE, .key = 1,
    .label = USB_WEBCAM_LABEL, .dynamic_choices = &row_choices, .choice_capacity = CHOICES,
};
#else
/* No other body has the mod yet. There the row would be on the DEVTOOLS page,
 * after NOR BACKUP (5). The menu generator reads ORDER as a plain number; the
 * page's header makes the mod need lib/dev-tools, so a body without it leaves
 * the mod out. */
#include "fm_dev_tools.h"
#include "fm_action_declare.h"
#include "fm_menu_declare.h"

static const struct FM_ActionChoiceDeclaration off_on[] = {{"OFF", 0, 0, "off"}, {"ON", 1, 0, "on"}};

static int row_read(uint32_t item)
{
    (void)item;
    return FM_UsbWebcam_row();
}

static enum FM_Result row_write(uint32_t item, int value)
{
    (void)item;
    FM_UsbWebcam_setRow(value);
    return FM_Result_DONE;
}

FM_ACTION(usb_webcam, .label = USB_WEBCAM_LABEL, .description = USB_WEBCAM_HELP, .read = row_read,
          .write = row_write, FM_CHOICES(off_on));
FM_MENU(usb_webcam, VALUE(usb_webcam));
FM_MENU_ATTACH(usb_webcam, IN(dev_tools), ORDER(6));
#endif

static void start(void)
{
    FM_UsbWebcam_offer();
}
FM_ON(FM_BootScreenOn, start);
