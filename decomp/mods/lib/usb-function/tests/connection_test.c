/* Host checks of when a new wish for the port applies and where a photo goes (../xp4/function.c): stock's four words
 * for "a connection is up" are plain variables here, and each call of connection_mode() is one of stock's reads of
 * its PC connection mode setting. */
#include <stdio.h>
#include <stdlib.h>

#include "../xp4/function.c"

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            exit(1); \
        } \
    } while (0)

/* The four words. */
volatile uint8_t usb_cable_state;
volatile uint32_t ui_keys_down, ui_pc_shooting_request, ui_pc_shooting_state;

/* The rest of stock's USB stack: linked, never reached by these checks. */
volatile uint8_t usb_function_mode, usb_request_type, usb_bulk_in_completion_owner, usb_bulk_in_physical_endpoint;
volatile uint8_t usb_bulk_in_continuation, usb_bulk_in_resource_index;
volatile uint32_t usb_request_value, usb_request_index, usb_request_length;
uint8_t usb_request_reply_byte;
static uint64_t unexpected(void)
{
    CHECK(!"stock's USB stack was called");
    return 0;
}
const struct usb_class_driver *usb_ptp_class_driver_get(void) { unexpected(); return 0; }
const struct usb_function_protocol *usb_tether_protocol_get(void) { unexpected(); return 0; }
void usb_function_open_complete(uint32_t result) { (void)result; unexpected(); }
void usb_device_descriptor_build(uint8_t **descriptor, uint16_t *length, uint32_t mode, uint32_t speed)
{
    (void)descriptor, (void)length, (void)mode, (void)speed;
    unexpected();
}
int32_t usb_configuration_descriptor_build(uint8_t **descriptor, uint16_t *length, uint32_t mode, uint32_t speed,
                                           uint32_t index)
{
    (void)descriptor, (void)length, (void)mode, (void)speed, (void)index;
    return (int32_t)unexpected();
}
int32_t usb_string_descriptor_build(uint8_t **descriptor, uint16_t *length, uint32_t mode, uint32_t speed,
                                    uint32_t index)
{
    return usb_configuration_descriptor_build(descriptor, length, mode, speed, index);
}
int32_t usb_other_speed_descriptor_build(uint8_t **descriptor, uint16_t *length, uint32_t mode, uint32_t speed,
                                         uint32_t index)
{
    return usb_configuration_descriptor_build(descriptor, length, mode, speed, index);
}
int32_t usb_device_qualifier_descriptor_build(uint8_t **descriptor, uint16_t *length, uint32_t mode, uint32_t speed)
{
    return usb_configuration_descriptor_build(descriptor, length, mode, speed, 0);
}
static uint32_t request(uint32_t phase, void **data, uint16_t *length)
{
    (void)phase, (void)data, (void)length;
    return (uint32_t)unexpected();
}
uint32_t usb_request_get_status(uint32_t phase, void **data, uint16_t *length) { return request(phase, data, length); }
uint32_t usb_request_clear_feature(uint32_t phase, void **data, uint16_t *length) { return request(phase, data, length); }
uint32_t usb_request_set_feature(uint32_t phase, void **data, uint16_t *length) { return request(phase, data, length); }
uint32_t usb_request_get_interface(uint32_t phase, void **data, uint16_t *length) { return request(phase, data, length); }
uint32_t usb_request_set_interface(uint32_t phase, void **data, uint16_t *length) { return request(phase, data, length); }
int32_t usb_bulk_endpoints_info(struct usb_bulk_endpoints_info *info) { (void)info; return (int32_t)unexpected(); }
void usb_endpoint_halt_clear(uint32_t endpoint, uint32_t resource) { (void)endpoint, (void)resource; unexpected(); }
int32_t dcache_clean_invalidate_range(void *address, uint32_t size)
{
    (void)address, (void)size;
    return (int32_t)unexpected();
}
void usb_endpoint_transfer_start(uint32_t type, void *buffer, uint32_t length, uint32_t endpoint, uint32_t chain)
{
    (void)type, (void)buffer, (void)length, (void)endpoint, (void)chain;
    unexpected();
}

/* Stock's UI and recorder, for photos. */
enum { ANNOUNCED = 0x77 };              /* any value: the hook passes stock's on */
volatile uint8_t ui_photo_to_card;
static unsigned int announcements, drops, put_offs;
static uint32_t announced_kept;
uint32_t ui_pc_photo_announce(uint32_t kept)
{
    announcements++;
    announced_kept = kept;
    return ANNOUNCED;
}
void ui_pc_photo_release(uint32_t all)
{
    CHECK(all == 0 && announcements);
    drops++;
}
void ui_event_put_off(uint32_t replace)
{
    CHECK(replace == 0);
    put_offs++;
}

/* The user's stored choice, and stock's other settings. */
enum { CARD_READER = 7, OTHER_PROPERTY = 0x313, OTHER_VALUE = 0x55 };
uint64_t setp_get_body(uint32_t property, uint32_t index)
{
    (void)index;
    return property == CONNECTION_MODE_PROPERTY ? CARD_READER : OTHER_VALUE;
}

static unsigned int changes;            /* calls of connection_changed ... */
static int changed_to;                  /* ... and what the last one said */
static void connection_changed(int wanted)
{
    CHECK(!connection_up());            /* never in the middle of a connection */
    changes++;
    changed_to = wanted;
}
static const struct FM_UsbFunction offer = {.connection_changed = connection_changed};

static uint32_t connection_mode(void)
{
    return (uint32_t)setting_get(CONNECTION_MODE_PROPERTY, 0);
}

static void cable(int in)               /* all four words, as at a plug and after an unplug */
{
    usb_cable_state = in != 0;
    ui_keys_down = in ? 1u << 0xd : 0;
    ui_pc_shooting_request = ui_pc_shooting_state = in ? PC_SHOOTING_USB : 0x8d;
}

static void begin(int answer)           /* no connection, and the wish `answer` applied */
{
    cable(0);
    FM_UsbFunction_wantConnection(answer);
    changes = 0;
    CHECK(connection_mode() == (answer ? CONNECTION_MODE_TETHER : CARD_READER));
}

/* With no connection up a wish applies before the call returns. */
static void test_at_once(void)
{
    begin(0);
    FM_UsbFunction_wantConnection(1);
    CHECK(changes == 1 && changed_to == 1 && connection_mode() == CONNECTION_MODE_TETHER);
    FM_UsbFunction_wantConnection(1);   /* the same wish again tells nobody */
    CHECK(changes == 1);
    FM_UsbFunction_wantConnection(0);
    CHECK(changes == 2 && changed_to == 0 && connection_mode() == CARD_READER);
}

static void word(unsigned int which, int up)
{
    switch (which) {
    case 0: usb_cable_state = up != 0; return;
    case 1: ui_keys_down = up ? 1u << 0xd | 1 : 1; return;      /* another key down is no cable */
    case 2: ui_pc_shooting_request = up ? PC_SHOOTING_USB : 0x8d; return;
    default: ui_pc_shooting_state = up ? PC_SHOOTING_USB : 0x8d; return;
    }
}

/* Each word alone holds a wish back, both ways, for as many reads as stock makes, and the wish applies at the second
 * read that finds all four clear. */
static void test_each_word_alone(void)
{
    unsigned int which, wanted, i;
    for (wanted = 0; wanted < 2; wanted++)
        for (which = 0; which < 4; which++) {
            uint32_t before = wanted ? CARD_READER : CONNECTION_MODE_TETHER;
            uint32_t after = wanted ? CONNECTION_MODE_TETHER : CARD_READER;
            begin(!wanted);
            word(which, 1);
            FM_UsbFunction_wantConnection((int)wanted);
            for (i = 0; i < 100; i++)
                CHECK(connection_mode() == before);
            CHECK(changes == 0);
            word(which, 0);
            CHECK(connection_mode() == before && changes == 0);
            CHECK(connection_mode() == after && changes == 1 && changed_to == (int)wanted);
            CHECK(connection_mode() == after && changes == 1);
        }
}

/* A connection seen again between the two reads starts the count again. */
static void test_second_read_in_a_row(void)
{
    begin(0);
    cable(1);
    FM_UsbFunction_wantConnection(1);
    cable(0);
    CHECK(connection_mode() == CARD_READER);
    usb_cable_state = 1;                /* plugged in again */
    CHECK(connection_mode() == CARD_READER);
    usb_cable_state = 0;
    CHECK(connection_mode() == CARD_READER && changes == 0);
    CHECK(connection_mode() == CONNECTION_MODE_TETHER && changes == 1);
}

/* A wish reversed while it waits is no wish: nothing changes, then or after the unplug. */
static void test_reversed_while_waiting(void)
{
    unsigned int i;
    begin(0);
    cable(1);
    FM_UsbFunction_wantConnection(1);
    CHECK(connection_mode() == CARD_READER);
    FM_UsbFunction_wantConnection(0);
    cable(0);
    for (i = 0; i < 10; i++)
        CHECK(connection_mode() == CARD_READER);
    CHECK(changes == 0);
    /* Reversed after the first read that found the connection over, and wished again: two reads from there. */
    cable(1);
    FM_UsbFunction_wantConnection(1);
    cable(0);
    CHECK(connection_mode() == CARD_READER);
    cable(1);
    FM_UsbFunction_wantConnection(0);
    FM_UsbFunction_wantConnection(1);
    cable(0);
    CHECK(connection_mode() == CARD_READER && changes == 0);
    CHECK(connection_mode() == CONNECTION_MODE_TETHER && changes == 1);
}

/* Wireless PC shooting is not a cable: it holds no wish. */
static void test_wireless(void)
{
    begin(0);
    ui_pc_shooting_request = ui_pc_shooting_state = 0x162;
    FM_UsbFunction_wantConnection(1);
    CHECK(changes == 1 && connection_mode() == CONNECTION_MODE_TETHER);
}

/* Where a photo goes: to the card as well, in the function's own USB connection and nowhere else. */
static uint32_t photo_goes(void)
{
    return (uint32_t)setting_get(PC_RECORD_PROPERTY, 0);
}

static void test_photo_setting(void)
{
    begin(0);
    CHECK(photo_goes() == OTHER_VALUE);         /* not wanted, no cable */
    cable(1);
    CHECK(photo_goes() == OTHER_VALUE);         /* stock's own connection */
    FM_UsbFunction_wantConnection(1);
    CHECK(photo_goes() == OTHER_VALUE);         /* and it stays stock's until its end */
    begin(1);
    CHECK(photo_goes() == OTHER_VALUE);         /* no connection */
    ui_pc_shooting_request = 0x162;
    CHECK(photo_goes() == OTHER_VALUE);         /* a wireless one */
    cable(1);
    CHECK(photo_goes() == PC_RECORD_CARD_TOO);  /* the function's */
    FM_UsbFunction_wantConnection(0);
    CHECK(photo_goes() == PC_RECORD_CARD_TOO);  /* the function's until its end */
    CHECK((uint32_t)shown_setting_get(PC_RECORD_PROPERTY, 0) == OTHER_VALUE);
    cable(0);
    CHECK(connection_mode() == CONNECTION_MODE_TETHER && connection_mode() == CARD_READER);
    CHECK(photo_goes() == OTHER_VALUE);
}

/* Stock always announces a photo as without the mod. The recorder's copy is dropped after that, one photo at a time,
 * in the function's connection only and only when the photo is on the card too. Under the same condition it is dropped
 * in place of putting the photo's event off. */
static void photo(uint32_t kept, unsigned int dropped)
{
    unsigned int announced = announcements, before = drops, late = put_offs;
    CHECK(photo_announce(kept) == ANNOUNCED);
    CHECK(announcements == announced + 1 && announced_kept == kept && drops == before + dropped && put_offs == late);
    if (!kept)
        return;
    photo_put_off(0);
    CHECK(announcements == announced + 1 && drops == before + 2 * dropped && put_offs == late + !dropped);
}

static void test_photo_dropped(void)
{
    ui_photo_to_card = 1;
    begin(0);
    photo(1, 0);
    cable(1);
    photo(1, 0);                        /* stock's own connection */
    FM_UsbFunction_wantConnection(1);
    photo(1, 0);                        /* and it stays stock's until its end */
    begin(1);
    ui_pc_shooting_request = ui_pc_shooting_state = 0x162;
    photo(1, 0);                        /* a wireless one */
    cable(1);
    photo(1, 1);
    photo(1, 1);
    photo(0, 0);                        /* no photo */
    ui_pc_shooting_state = 0x8d;        /* no computer on the cable */
    photo(1, 1);
    ui_photo_to_card = 0;               /* only the recorder has it: kept */
    photo(1, 0);
    ui_photo_to_card = 2;
    photo(1, 0);
    ui_photo_to_card = 1;
    FM_UsbFunction_wantConnection(0);
    photo(1, 1);                        /* the function's until its end */
    cable(0);
    CHECK(connection_mode() == CONNECTION_MODE_TETHER && connection_mode() == CARD_READER);
    photo(1, 0);
}

/* Only these two settings are answered, and the menu's read of it is stock's. */
static void test_other_reads(void)
{
    begin(1);
    CHECK((uint32_t)setting_get(OTHER_PROPERTY, 0) == OTHER_VALUE);
    CHECK((uint32_t)shown_setting_get(CONNECTION_MODE_PROPERTY, 0) == CARD_READER);
}

const usb_standard_request_handler usb_standard_request_table[12];

int main(void)
{
    FM_UsbFunction_offer(&offer);
    test_at_once();
    test_each_word_alone();
    test_second_read_in_a_row();
    test_reversed_while_waiting();
    test_wireless();
    test_photo_setting();
    test_photo_dropped();
    test_other_reads();
    puts("usb-function connection: ok");
    return 0;
}
