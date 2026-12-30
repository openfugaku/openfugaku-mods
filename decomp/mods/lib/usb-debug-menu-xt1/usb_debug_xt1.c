#include "x70mod.h"
#include "fm_event.h"
#include "api.h"
#include "fm_usb_debug.h"
#include "x70_mod_settings.h"
#include "xt1_row_text.h"
#include "xt1_setup_menu.h"

#include <stdint.h>

enum {
    DEVTOOLS_ROW_KEY = 0x7f10,
    USB_DEBUG_ROW_KEY = 0x7f11,
    ROOT_CHILD_CAPACITY = XT1_SETUP_STOCK_ROWS + 2,
    ROOT_RECORD_CAPACITY = XT1_SETUP_STOCK_ROWS + 1,
};

XT1_ROW_TEXT_RESOURCE(usb_debug_devtools_text, "DEVTOOLS");
XT1_ROW_TEXT_RESOURCE(usb_debug_row_text, "USB DEBUGGING");
XT1_ROW_TEXT_RESOURCE(usb_debug_off_text, "OFF");
XT1_ROW_TEXT_RESOURCE(usb_debug_on_text, "ON");

static unsigned int page_current(void *context)
{
    (void)context;
    return 0;
}

static unsigned int page_count(void *context)
{
    (void)context;
    return 0;
}

static unsigned int page_key(void *context, unsigned int index)
{
    (void)context;
    (void)index;
    return 0;
}

static unsigned int page_resource(void *context, unsigned int index)
{
    (void)context;
    (void)index;
    return XT1_ROW_TEXT_ID(usb_debug_devtools_text);
}

static unsigned int usb_debug_current(void *context)
{
    (void)context;
    return FM_UsbDebug_read() != 0;
}

static unsigned int usb_debug_count(void *context)
{
    (void)context;
    return 2;
}

static unsigned int usb_debug_key(void *context, unsigned int index)
{
    (void)context;
    return index < 2u ? index : 0u;
}

static unsigned int usb_debug_resource(void *context, unsigned int index)
{
    (void)context;
    if (index == 0u) return XT1_ROW_TEXT_ID(usb_debug_off_text);
    if (index == 1u) return XT1_ROW_TEXT_ID(usb_debug_on_text);
    return 0u;
}

static unsigned int usb_debug_value_resource(void *context, unsigned int key)
{
    return usb_debug_resource(context, key);
}

static void usb_debug_refresh_parent_value(unsigned int key);

static void usb_debug_apply(void *context, unsigned int key)
{
    (void)context;
    if (key > 1u) return;
    FM_UsbDebug_apply(key);
    if (FM_UsbDebug_read() == key)
        usb_debug_refresh_parent_value(key);
}

static X70_SHARED struct x70_mod_setting devtools_setting = {
    .id = 0u,
    .parent_setting = 5u,
    .row_key = DEVTOOLS_ROW_KEY,
    .current = page_current,
    .count = page_count,
    .key = page_key,
    .resource = page_resource,
    .native_transaction = { X70_MOD_SETTING_MOD_RAM, { 0 }, { 0 } },
};

static X70_SHARED struct x70_mod_setting usb_debug_setting = {
    .id = 0u,
    .parent_setting = 0u,
    .row_key = USB_DEBUG_ROW_KEY,
    .current = usb_debug_current,
    .count = usb_debug_count,
    .key = usb_debug_key,
    .resource = usb_debug_resource,
    .value_resource = usb_debug_value_resource,
    .apply = usb_debug_apply,
    .native_transaction = { X70_MOD_SETTING_MOD_RAM, { 0 }, { 0 } },
};

static X70_SHARED struct x70_mod_setting_state devtools_state;
static X70_SHARED struct x70_mod_setting_state usb_debug_state;
static X70_SHARED struct xt1_menu_root_build setup_build;
static X70_SHARED struct xt1_option_child root_children_a[ROOT_CHILD_CAPACITY];
static X70_SHARED struct xt1_option_child root_children_b[ROOT_CHILD_CAPACITY];
static X70_SHARED struct xt1_menu_record root_records_a[ROOT_RECORD_CAPACITY];
static X70_SHARED struct xt1_menu_record root_records_b[ROOT_RECORD_CAPACITY];
static X70_SHARED struct xt1_menu_root_allocation root_allocations[1];
static X70_SHARED struct xt1_option_node devtools_node;
static X70_SHARED struct xt1_option_child devtools_children[2];
static X70_SHARED struct xt1_menu_record devtools_records[1];
static X70_SHARED struct xt1_option_node usb_debug_node;
static X70_SHARED struct xt1_option_child usb_debug_children[3];
static X70_SHARED struct xt1_menu_record usb_debug_records[2];
static X70_SHARED unsigned int initialization_state;

static void usb_debug_refresh_parent_value(unsigned int key)
{
    struct xt1_option_node *published_root;
    struct xt1_option_child *children;
    struct xt1_menu_record *records;
    unsigned int table, index;

    if (initialization_state != 1u || setup_build.active_table > 1u ||
        !setup_build.root_slot)
        return;
    published_root = *setup_build.root_slot;
    table = setup_build.active_table;
    if (published_root != &setup_build.root ||
        published_root->word[8] != (uint32_t)(uintptr_t)
            setup_build.children[table] ||
        published_root->word[9] != (uint32_t)(uintptr_t)
            setup_build.records[table])
        return;

    children = setup_build.children[table];
    records = setup_build.records[table];
    for (index = 0; index < setup_build.row_count; ++index) {
        if (children[index].key == DEVTOOLS_ROW_KEY) {
            records[index].word[0] = usb_debug_value_resource(0, key);
            __asm__ volatile("dmb" ::: "memory");
            return;
        }
    }
}

int usb_debug_xt1_menu_initialize(void)
{
    struct xt1_menu_root_page_storage page_storage;
    struct xt1_menu_record devtools_row;
    struct xt1_menu_record usb_debug_row;
    unsigned int devtools_id;
    unsigned int usb_debug_id;

    if (initialization_state == 1u) return 0;
    if (initialization_state != 0u) return -1;
    initialization_state = 2u;

    if (xt1_setup_menu_begin(&setup_build,
            root_children_a, root_children_b, ROOT_CHILD_CAPACITY,
            root_records_a, root_records_b, ROOT_RECORD_CAPACITY,
            root_allocations, 1u) < 0)
        return -1;
    if ((x70_mod_setting_register)(&devtools_setting, &devtools_state,
                                  &devtools_setting) < 0)
        return -1;
    devtools_id = x70_mod_setting_id_for_owner(&devtools_setting);
    if (!devtools_id) return -1;

    usb_debug_setting.parent_setting = devtools_id;
    if ((x70_mod_setting_register)(&usb_debug_setting, &usb_debug_state,
                                  &usb_debug_setting) < 0)
        return -1;
    usb_debug_id = x70_mod_setting_id_for_owner(&usb_debug_setting);
    if (!usb_debug_id) return -1;

    devtools_row = (struct xt1_menu_record){{
        0u, XT1_ROW_TEXT_ID(usb_debug_devtools_text), 0u, 0u, 0u
    }};
    usb_debug_row = (struct xt1_menu_record){{
        usb_debug_value_resource(0, usb_debug_current(0)),
        XT1_ROW_TEXT_ID(usb_debug_row_text), 0u, 0u, 0u
    }};
    page_storage.node = &devtools_node;
    page_storage.children = devtools_children;
    page_storage.child_capacity = 2u;
    page_storage.records = devtools_records;
    page_storage.record_capacity = 1u;
    page_storage.option.node = &usb_debug_node;
    page_storage.option.children = usb_debug_children;
    page_storage.option.child_capacity = 3u;
    page_storage.option.records = usb_debug_records;
    page_storage.option.record_bytes = sizeof(usb_debug_records);

    if (xt1_setup_menu_append_page(&setup_build, devtools_id,
            DEVTOOLS_ROW_KEY, &devtools_row, usb_debug_id, USB_DEBUG_ROW_KEY,
            &usb_debug_row, &page_storage) != 2)
        return -1;
    if (xt1_setup_menu_publish(&setup_build) < 0) return -1;

    initialization_state = 1u;
    return 0;
}

static void usb_debug_xt1_menu_late_init(void)
{
    (void)usb_debug_xt1_menu_initialize();
}

FM_ON(FM_BootScreenOn, usb_debug_xt1_menu_late_init);
