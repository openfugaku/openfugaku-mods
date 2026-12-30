#include <stdint.h>

#include "x70_menu.h"
#include "xpp_settings.h"
#include "xpp_stock_feel_icons.h"

enum {
    USB_DEBUG_INDEX = 0xf7,
    USB_DEBUG_PHYSICAL_VBUS = 1u << 14,
    USB_DEBUG_DEBOUNCED_VBUS = 1u,
    USB_DEBUG_DISCONNECTED = 2
};

extern const struct x70_menu_item dev_tools_item;
extern const unsigned char xt20_usb_debug_expected_cache[];
extern const volatile uintptr_t xt20_usb_debug_cfg_pointer_cell;
extern const volatile uint32_t xt20_usb_debug_physical_vbus;
extern const volatile uint32_t xt20_usb_debug_debounced_vbus;
extern const volatile uint16_t xt20_usb_debug_driver_state;
extern const volatile uint8_t xt20_usb_debug_context_state;
extern const volatile uint8_t xt20_usb_debug_cable_decision;
extern unsigned char xt20_usb_debug_cfg_get(unsigned int index);
extern void xt20_usb_debug_cfg_set_ram(unsigned int index, unsigned int value);

static const char *const debug_labels[] = {"OFF", "ON"};
enum { USB_DEBUG_CHOICES = sizeof(debug_labels) / sizeof(debug_labels[0]) };

/* Native cursor movement previews a value. Only MENU/OK applies it to F7. */
static unsigned int debug_selection;
static int debug_synced;

static int FM_UsbDebugCacheReady(void)
{
    return xt20_usb_debug_cfg_pointer_cell == (uintptr_t)xt20_usb_debug_expected_cache;
}

static unsigned int FM_UsbDebugCount(const struct x70_menu_item *item)
{
    (void)item;
    return USB_DEBUG_CHOICES;
}

static const char *FM_UsbDebugLabel(const struct x70_menu_item *item, unsigned int index)
{
    (void)item;
    return debug_labels[index];
}

static int FM_UsbDebugSelection(const struct x70_menu_item *item)
{
    (void)item;
    /* The row shows the camera's own F7 state, synced once the cache is
     * ready; staging and committing supersede the sync. */
    if (!debug_synced && FM_UsbDebugCacheReady()) {
        debug_selection = xt20_usb_debug_cfg_get(USB_DEBUG_INDEX) != 0;
        debug_synced = 1;
    }
    return debug_selection;
}

static void FM_UsbDebugStage(const struct x70_menu_item *item, unsigned int index)
{
    (void)item;
    debug_selection = index;
    debug_synced = 1;
}

static void FM_UsbDebugCommit(const struct x70_menu_item *item, unsigned int index)
{
    unsigned int current;
    (void)item;

    if (!FM_UsbDebugCacheReady()) {
        debug_selection = 0;
        return;
    }
    current = xt20_usb_debug_cfg_get(USB_DEBUG_INDEX);
    if (current != index &&
        !(xt20_usb_debug_physical_vbus & USB_DEBUG_PHYSICAL_VBUS) &&
        !(xt20_usb_debug_debounced_vbus & USB_DEBUG_DEBOUNCED_VBUS) &&
        xt20_usb_debug_driver_state == USB_DEBUG_DISCONNECTED &&
        xt20_usb_debug_context_state == USB_DEBUG_DISCONNECTED &&
        xt20_usb_debug_cable_decision == 0) {
        xt20_usb_debug_cfg_set_ram(USB_DEBUG_INDEX, index);
        __asm__ volatile ("dmb sy" ::: "memory");
        current = xt20_usb_debug_cfg_get(USB_DEBUG_INDEX);
    }
    debug_selection = current != 0;
    debug_synced = 1;
}

static const struct x70_menu_choices debug_choices = {
    .count = FM_UsbDebugCount, .label = FM_UsbDebugLabel,
    .current = FM_UsbDebugSelection, .apply = FM_UsbDebugStage,
    .commit = FM_UsbDebugCommit,
};

X70_MENU_ITEM(usb_debug_item, VALUE) = {
    .parent_item = &dev_tools_item, .key = 0,
    .label = "USB DEBUGGING",
    .icon_resource = FM_STOCK_ICON(usb_debug),
    .dynamic_choices = &debug_choices, .choice_capacity = USB_DEBUG_CHOICES,
};
