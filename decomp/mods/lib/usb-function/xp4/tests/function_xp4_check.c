/* Host conformance check for decomp/mods/lib/usb-function/xp4/function.c.
 *
 * Complements ../../tests/connection_test.c by covering claim lifecycle,
 * class-driver callbacks, bulk IN helpers, GET_DESCRIPTOR hooks, standard
 * request overrides, and parameterized XP4 body defines (X-S10/X-T4 and X-T3). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../function.c"

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            exit(1); \
        } \
    } while (0)

/* Stock globals referenced by function.c. */
volatile uint8_t usb_cable_state, ui_photo_to_card;
volatile uint32_t ui_keys_down, ui_pc_shooting_request, ui_pc_shooting_state;
volatile uint8_t usb_function_mode, usb_request_type;
volatile uint8_t usb_bulk_in_completion_owner, usb_bulk_in_physical_endpoint;
volatile uint8_t usb_bulk_in_continuation, usb_bulk_in_resource_index;
volatile uint32_t usb_request_value, usb_request_index, usb_request_length;
uint8_t usb_request_reply_byte;
const usb_standard_request_handler usb_standard_request_table[12];

/* Stock class driver and protocol stubs. */
static const struct usb_class_driver stock_class_driver = {0};
static const struct usb_function_protocol stock_protocol = {0};
static unsigned int open_complete_calls, stock_cd_calls, stock_proto_calls;
static uint32_t last_open_result;

const struct usb_class_driver *usb_ptp_class_driver_get(void)
{
    stock_cd_calls++;
    return &stock_class_driver;
}

const struct usb_function_protocol *usb_tether_protocol_get(void)
{
    stock_proto_calls++;
    return &stock_protocol;
}

void usb_function_open_complete(uint32_t result)
{
    open_complete_calls++;
    last_open_result = result;
}

/* Descriptor builder stubs. */
static uint8_t stock_device_desc[DEVICE_LENGTH] = {
    18, 1, 0x00, 0x02, 0, 0, 0, 64, 0xcb, 0x04, 0x01, 0x02, 0x00, 0x01, 1, 2, 3, 1,
};
static uint8_t stock_config_desc[9] = {9, 2, 9, 0, 1, 1, 0, 0xc0, 50};
static uint8_t stock_string_desc[4] = {4, 3, 'X', 0};
static unsigned int stock_dev_calls, stock_cfg_calls, stock_str_calls, stock_qual_calls, stock_other_calls;

void usb_device_descriptor_build(uint8_t **descriptor, uint16_t *length, uint32_t mode, uint32_t speed)
{
    (void)mode;
    (void)speed;
    stock_dev_calls++;
    *descriptor = stock_device_desc;
    *length = DEVICE_LENGTH;
}

int32_t usb_configuration_descriptor_build(uint8_t **descriptor, uint16_t *length, uint32_t mode,
                                           uint32_t speed, uint32_t index)
{
    (void)mode;
    (void)speed;
    (void)index;
    stock_cfg_calls++;
    *descriptor = stock_config_desc;
    *length = sizeof stock_config_desc;
    return 0;
}

int32_t usb_string_descriptor_build(uint8_t **descriptor, uint16_t *length, uint32_t mode, uint32_t speed,
                                    uint32_t index)
{
    (void)mode;
    (void)speed;
    (void)index;
    stock_str_calls++;
    *descriptor = stock_string_desc;
    *length = sizeof stock_string_desc;
    return 0;
}

int32_t usb_device_qualifier_descriptor_build(uint8_t **descriptor, uint16_t *length, uint32_t mode, uint32_t speed)
{
    (void)descriptor;
    (void)length;
    (void)mode;
    (void)speed;
    stock_qual_calls++;
    return 0;
}

int32_t usb_other_speed_descriptor_build(uint8_t **descriptor, uint16_t *length, uint32_t mode,
                                         uint32_t speed, uint32_t index)
{
    (void)descriptor;
    (void)length;
    (void)mode;
    (void)speed;
    (void)index;
    stock_other_calls++;
    return 0;
}

/* Standard request fallback stubs. */
enum {
    STOCK_GET_STATUS = 0x101u,
    STOCK_CLEAR_FEATURE = 0x102u,
    STOCK_SET_FEATURE = 0x103u,
    STOCK_GET_INTERFACE = 0x104u,
    STOCK_SET_INTERFACE = 0x105u,
};
static unsigned int stock_req_calls;

uint32_t usb_request_get_status(uint32_t p, void **d, uint16_t *l) { (void)p; (void)d; (void)l; stock_req_calls++; return STOCK_GET_STATUS; }
uint32_t usb_request_clear_feature(uint32_t p, void **d, uint16_t *l) { (void)p; (void)d; (void)l; stock_req_calls++; return STOCK_CLEAR_FEATURE; }
uint32_t usb_request_set_feature(uint32_t p, void **d, uint16_t *l) { (void)p; (void)d; (void)l; stock_req_calls++; return STOCK_SET_FEATURE; }
uint32_t usb_request_get_interface(uint32_t p, void **d, uint16_t *l) { (void)p; (void)d; (void)l; stock_req_calls++; return STOCK_GET_INTERFACE; }
uint32_t usb_request_set_interface(uint32_t p, void **d, uint16_t *l) { (void)p; (void)d; (void)l; stock_req_calls++; return STOCK_SET_INTERFACE; }

/* Endpoint info, halt clear, cache, and transfer stubs. */
static int32_t stub_ep_rc;
static struct usb_bulk_endpoints_info stub_ep_info = {
    .out_address = 0x01, .out_max_packet = 512, .out_halted = 0,
    .in_address = 0x81, .in_max_packet = 512, .in_halted = 0,
};
static unsigned int halt_clear_calls, dcache_calls, xfer_calls;
static uint32_t last_hc_ep, last_hc_res, last_xfer_type, last_xfer_len, last_xfer_ep, last_xfer_chain;
static const void *last_dcache_addr, *last_xfer_buf;
static uint32_t last_dcache_size;

int32_t usb_bulk_endpoints_info(struct usb_bulk_endpoints_info *info)
{
    if (stub_ep_rc)
        return stub_ep_rc;
    *info = stub_ep_info;
    return 0;
}

void usb_endpoint_halt_clear(uint32_t ep, uint32_t res)
{
    halt_clear_calls++;
    last_hc_ep = ep;
    last_hc_res = res;
}

int32_t dcache_clean_invalidate_range(void *address, uint32_t size)
{
    dcache_calls++;
    last_dcache_addr = address;
    last_dcache_size = size;
    return 0;
}

void usb_endpoint_transfer_start(uint32_t type, void *buf, uint32_t len, uint32_t ep, uint32_t chain)
{
    xfer_calls++;
    last_xfer_type = type;
    last_xfer_buf = buf;
    last_xfer_len = len;
    last_xfer_ep = ep;
    last_xfer_chain = chain;
}

/* Settings & photo stubs required to link function.c. */
uint64_t setp_get_body(uint32_t property, uint32_t index)
{
    (void)index;
    return property == XP4_PC_CONNECTION_MODE_PROPERTY ? 0 : 0x42;
}
uint32_t ui_pc_photo_announce(uint32_t kept) { return kept; }
void ui_pc_photo_release(uint32_t all) { (void)all; }
void ui_event_put_off(uint32_t replace) { (void)replace; }

/* Mock offered USB function. */
static int mock_claim_answer;
static unsigned int mock_closed_calls, mock_in_reset_calls, mock_in_done_calls;
static int mock_last_cut, mock_restart_in_done;
static enum FM_UsbFunctionReply mock_setup_reply;
static int mock_data_received_rc;
static uint32_t mock_cfg_len, mock_prod_len;
static uint8_t mock_last_product_idx;
static uint8_t mock_tx_buf[64];
static char last_object_name[32];
static uint32_t last_object_bytes;
static unsigned int object_calls;

static int mock_claim(void) { return mock_claim_answer; }
static void mock_closed(void) { mock_closed_calls++; }
static void mock_device(uint8_t *desc) { desc[4] = 0xef; desc[5] = 0x02; desc[6] = 0x01; }
static uint32_t mock_config(const uint8_t *stock, uint32_t stock_len, uint8_t prod_idx, uint8_t *out, uint32_t cap)
{
    (void)stock;
    (void)stock_len;
    mock_last_product_idx = prod_idx;
    if (!mock_cfg_len || mock_cfg_len > cap)
        return 0;
    memset(out, 0xaa, mock_cfg_len);
    return mock_cfg_len;
}
static uint32_t mock_product(uint8_t *out, uint32_t cap)
{
    if (!mock_prod_len || mock_prod_len > cap)
        return 0;
    out[0] = (uint8_t)mock_prod_len;
    out[1] = 3;
    return mock_prod_len;
}
static enum FM_UsbFunctionReply mock_setup(const struct FM_UsbFunctionSetup *s, void **data, uint32_t *len)
{
    (void)s;
    *data = mock_tx_buf;
    *len = 16;
    return mock_setup_reply;
}
static int mock_data_received(void) { return mock_data_received_rc; }
static void mock_in_reset(void) { mock_in_reset_calls++; }
static void mock_in_done(int cut)
{
    mock_in_done_calls++;
    mock_last_cut = cut;
    if (mock_restart_in_done) {
        mock_restart_in_done = 0;
        CHECK(FM_UsbFunction_inStart(mock_tx_buf, 12) == 1);
    }
}

static const struct FM_UsbFunction mock_fn = {
    .interface_count = 2,
    .in_interface = 1,
    .claim = mock_claim,
    .closed = mock_closed,
    .device = mock_device,
    .configuration = mock_config,
    .product = mock_product,
    .setup = mock_setup,
    .data_received = mock_data_received,
    .in_reset = mock_in_reset,
    .in_done = mock_in_done,
};

static void on_object(const char *name, uint32_t bytes)
{
    object_calls++;
    strncpy(last_object_name, name, sizeof last_object_name - 1);
    last_object_name[sizeof last_object_name - 1] = 0;
    last_object_bytes = bytes;
}

static void reset_state(void)
{
    usb_function_mode = MODE_TETHER;
    usb_bulk_in_physical_endpoint = 3;
    usb_bulk_in_resource_index = 7;
    usb_bulk_in_completion_owner = 0;
    usb_bulk_in_continuation = 1;
    stub_ep_rc = 0;
    stub_ep_info.in_halted = 0;
    stub_ep_info.in_max_packet = 512;
    stub_ep_info.in_address = 0x81;
    mock_claim_answer = 1;
    mock_cfg_len = 32;
    mock_prod_len = 12;
    mock_setup_reply = FM_UsbFunctionReply_ACK;
    mock_data_received_rc = 0;
    mock_restart_in_done = 0;
    FM_UsbFunction_offer(&mock_fn);
}

int main(void)
{
    reset_state();

    /* 1. Unoffered or refused claim falls back to stock protocol and class driver. */
    FM_UsbFunction_offer(0);
    CHECK(protocol_get() == &stock_protocol && stock_proto_calls == 1);
    CHECK(class_driver_get() == &stock_class_driver && stock_cd_calls == 1);

    FM_UsbFunction_offer(&mock_fn);
    mock_claim_answer = 0;
    CHECK(protocol_get() == &stock_protocol && stock_proto_calls == 2);
    CHECK(class_driver_get() == &stock_class_driver && stock_cd_calls == 2);

    /* 2. Claimed tether connection uses our protocol/driver; non-tether mode does not. */
    mock_claim_answer = 1;
    const struct usb_function_protocol *proto = protocol_get();
    CHECK(proto == &protocol);
    usb_function_mode = 2; /* card reader */
    CHECK(class_driver_get() == &stock_class_driver && stock_cd_calls == 3);
    usb_function_mode = MODE_TETHER;
    const struct usb_class_driver *cd = class_driver_get();
    CHECK(cd == &class_driver);

    /* 3. Protocol lifecycle and object notifications. */
    proto->open();
    CHECK(open_complete_calls == 1 && last_open_result == 0);
    FM_UsbFunction_onObject(on_object);
    char obj_name[] = "Z:\\LIVE0007.JPG";
    char *names[] = {obj_name};
    uint32_t sizes[] = {12345};
    CHECK(proto->add_image(1, names, sizes, 0, 0, 0) == 0);
    CHECK(object_calls == 1 && strcmp(last_object_name, obj_name) == 0 && last_object_bytes == 12345);
    CHECK(proto->add_image(0, 0, 0, 0, 0, 0) == 0 && object_calls == 1);
    CHECK(proto->clear_image(-1, 0) == 0);
    CHECK(proto->notify_dev_prop_changed(0xd174) == 0);
    proto->close();
    CHECK(mock_closed_calls == 1);

    /* 4. Class driver callbacks. */
    struct usb_setup_record sr = {0x21, 1, {0, 0}, 0, 0, 16};
    void *data = 0;
    uint32_t len = 99;
    mock_setup_reply = FM_UsbFunctionReply_ACK;
    CHECK(cd->setup(&sr, &data, &len) == ACTION_NONE && len == 0);
    mock_setup_reply = FM_UsbFunctionReply_DATA_OUT;
    CHECK(cd->setup(&sr, &data, &len) == ACTION_EP0_DATA_NOTIFY && len == 16 && data == mock_tx_buf);
    mock_setup_reply = FM_UsbFunctionReply_DATA_IN;
    CHECK(cd->setup(&sr, &data, &len) == ACTION_EP0_STATUS_NOTIFY && len == 16);
    mock_setup_reply = FM_UsbFunctionReply_STALL;
    CHECK(cd->setup(&sr, &data, &len) == ACTION_EP0_STALL);

    CHECK(cd->ep0_data_done(1) == ACTION_EP0_STALL);
    mock_data_received_rc = 0;
    CHECK(cd->ep0_data_done(0) == ACTION_NONE);
    mock_data_received_rc = 1;
    CHECK(cd->ep0_data_done(0) == ACTION_BULK_IN_HALT_CLEAR);
    CHECK(cd->out_done(&data, &len, 8) == ACTION_BULK_OUT_STALL);
    CHECK(cd->in_request(&data, &len) == ACTION_BULK_IN_WAIT);

    /* 5. Bulk IN helpers & in_done chaining. */
    CHECK(FM_UsbFunction_inMaxPacket() == 512);
    CHECK(FM_UsbFunction_inStart(mock_tx_buf, 32) == 1);
    CHECK(dcache_calls == 1 && last_dcache_addr == mock_tx_buf && last_dcache_size == 32);
    CHECK(xfer_calls == 1 && last_xfer_type == TRANSFER_NORMAL && last_xfer_buf == mock_tx_buf &&
          last_xfer_len == 32 && last_xfer_ep == 3 && last_xfer_chain == 0);
    CHECK(usb_bulk_in_completion_owner == COMPLETION_OWNER_CLASS && usb_bulk_in_continuation == 0);

    CHECK(cd->in_done(1) == ACTION_NONE);
    CHECK(mock_in_done_calls == 1 && mock_last_cut == 1);
    mock_restart_in_done = 1;
    CHECK(cd->in_done(0) == ACTION_BULK_COMPLETION_NOTIFY);
    CHECK(mock_in_done_calls == 2 && mock_last_cut == 0 && xfer_calls == 2);

    stub_ep_info.in_halted = 1;
    CHECK(FM_UsbFunction_inMaxPacket() == 0);
    CHECK(FM_UsbFunction_inStart(mock_tx_buf, 8) == 0);
    stub_ep_info.in_halted = 0;
    stub_ep_rc = -1;
    CHECK(FM_UsbFunction_inMaxPacket() == 0);
    stub_ep_rc = 0;

    /* 6. GET_DESCRIPTOR hooks. */
    uint8_t *desc = 0;
    uint16_t dlen = 0;
    device_build(&desc, &dlen, MODE_TETHER, 1);
    CHECK(desc == device && dlen == DEVICE_LENGTH && desc[4] == 0xef && desc[5] == 0x02 && desc[6] == 0x01);
    CHECK(product_index == 2);

    configuration_build(&desc, &dlen, MODE_TETHER, 1, 0);
    CHECK(desc == configuration && dlen == 32 && mock_last_product_idx == 2);
    mock_cfg_len = 0;
    configuration_build(&desc, &dlen, MODE_TETHER, 1, 0);
    CHECK(desc == stock_config_desc && dlen == sizeof stock_config_desc);

    CHECK(string_build(&desc, &dlen, MODE_TETHER, 1, 1) == 0 && desc == stock_string_desc);
    CHECK(string_build(&desc, &dlen, MODE_TETHER, 1, 2) == 0 && desc == product && dlen == 12);
    mock_prod_len = 0;
    CHECK(string_build(&desc, &dlen, MODE_TETHER, 1, 2) == 0 && desc == stock_string_desc);

    CHECK(qualifier_build(&desc, &dlen, MODE_TETHER, 1) == 1 && stock_qual_calls == 0);
    CHECK(other_speed_build(&desc, &dlen, MODE_TETHER, 1, 0) == 1 && stock_other_calls == 0);

    /* 7. Standard request hooks. */
    void *rdata = 0;
    uint16_t rlen = 99;
    usb_request_type = 0x82;
    usb_request_value = 0;
    usb_request_index = 0x81;
    usb_request_length = 2;
    stub_ep_info.in_halted = 1;
    CHECK(get_status(PHASE_SETUP, &rdata, &rlen) == ACTION_NONE && rlen == 2 && ((uint8_t *)rdata)[0] == 1);
    stub_ep_info.in_halted = 0;
    CHECK(get_status(PHASE_SETUP, &rdata, &rlen) == ACTION_NONE && ((uint8_t *)rdata)[0] == 0);
    usb_request_type = 0x81;
    usb_request_index = 1;
    CHECK(get_status(PHASE_SETUP, &rdata, &rlen) == ACTION_NONE && ((uint8_t *)rdata)[0] == 0);
    usb_request_index = 2; /* out of range -> stock */
    CHECK(get_status(PHASE_SETUP, &rdata, &rlen) == STOCK_GET_STATUS);

    usb_request_type = 0x02;
    usb_request_index = 0x81;
    usb_request_length = 0;
    CHECK(set_feature(PHASE_SETUP, &rdata, &rlen) == ACTION_BULK_IN_STALL && rlen == 0);
    CHECK(mock_in_reset_calls == 1 && halt_clear_calls == 1 && last_hc_ep == 3 && last_hc_res == 7);
    stub_ep_info.in_halted = 1;
    CHECK(set_feature(PHASE_SETUP, &rdata, &rlen) == ACTION_NONE && halt_clear_calls == 1);
    stub_ep_info.in_halted = 0;

    CHECK(clear_feature(PHASE_SETUP, &rdata, &rlen) == ACTION_BULK_IN_HALT_CLEAR && mock_in_reset_calls == 2);
    usb_request_index = 0x01; /* bulk OUT -> stock */
    CHECK(clear_feature(PHASE_SETUP, &rdata, &rlen) == STOCK_CLEAR_FEATURE);

    usb_request_type = 0x01;
    usb_request_index = 0; /* control interface */
    CHECK(set_interface(PHASE_SETUP, &rdata, &rlen) == ACTION_NONE && mock_in_reset_calls == 2);
    usb_request_index = 1; /* in_interface */
    CHECK(set_interface(PHASE_SETUP, &rdata, &rlen) == ACTION_BULK_IN_HALT_CLEAR && mock_in_reset_calls == 3);
    usb_request_index = 2;
    CHECK(set_interface(PHASE_SETUP, &rdata, &rlen) == STOCK_SET_INTERFACE);

    usb_request_type = 0x81;
    usb_request_index = 1;
    CHECK(get_interface(PHASE_SETUP, &rdata, &rlen) == ACTION_NONE && rlen == 1 && *(uint8_t *)rdata == 0);
    usb_request_index = 2;
    CHECK(get_interface(PHASE_SETUP, &rdata, &rlen) == STOCK_GET_INTERFACE);

    /* 8. Parameterized body defines: cable key, connection mode, and PC record properties. */
    usb_cable_state = 0;
    ui_pc_shooting_request = ui_pc_shooting_state = 0x8d;
    ui_keys_down = 1u << XPP_MENU_USB_CABLE_KEY;
    FM_UsbFunction_wantConnection(1);
    CHECK((uint32_t)setting_get(XP4_PC_CONNECTION_MODE_PROPERTY, 0) == 0);
    ui_keys_down = 0;
    CHECK((uint32_t)setting_get(XP4_PC_CONNECTION_MODE_PROPERTY, 0) == 0);
    CHECK((uint32_t)setting_get(XP4_PC_CONNECTION_MODE_PROPERTY, 0) == XP4_PC_CONNECTION_MODE_USB_TETHER_AUTO);
    ui_pc_shooting_request = XP4_UI_PC_SHOOTING_USB;
    CHECK((uint32_t)setting_get(XP4_PC_SHOOTING_RECORD_PROPERTY, 0) == XP4_PC_SHOOTING_RECORD_CARD_TOO);

    puts("usb-function xp4 host checks ok");
    return 0;
}
