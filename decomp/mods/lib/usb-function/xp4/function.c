/* X-Processor 4 provider of lib/usb-function.
 *
 * The stock USB stack looks three things up when it serves a host, and each
 * lookup is hooked: the class driver (eight callbacks for class requests and
 * transfer events), the protocol object of a tether connection (eight
 * entries the function start-up and the PC-shooting service call), and the
 * descriptors and five standard requests. While a connection is the offered
 * function's, the hooks answer for it; otherwise each one calls stock and
 * returns stock's answer unchanged. Controller set-up, endpoint programming
 * and interrupt handling are never touched: SET_CONFIGURATION and the
 * endpoint lookups keep reading stock's own configuration descriptor, which
 * is why the descriptor hooks sit on the GET_DESCRIPTOR call sites and not on
 * the builders. Every call hook replaces one named bl instruction
 * (FM_HOOK_BL), which is the call-site form the Cortex-A7 card build applies;
 * each replacement calls the stock routine the site called.
 *
 * Outside the USB stack are the call inside stock's settings getter, which is
 * how the camera is made to set a tether connection up while the function wants
 * the port ("The connection the function can claim" below), and the calls with
 * which stock's UI announces a photo to the computer, or puts that off ("A photo
 * during the function's connection").
 *
 * Everything here runs in stock's
 * USB task (0x3c), so there is no locking. The settings getter hooks run in
 * whichever task reads a setting and the photo hooks in the UI task, and all
 * they share is three bytes, each written whole: what
 * FM_UsbFunction_wantConnection asked for, the answer the current connection
 * keeps, and whether that connection was seen to be over. */
#include "x70mod.h"
#include "../include/fm_usb_function.h"

/* Stock action words (usb_action_apply). */
enum {
    ACTION_NONE = 0,
    ACTION_EP0_STALL = 0x2,
    ACTION_EP0_DATA_NOTIFY = 0x01000000,    /* call ep0_data_done after the OUT data stage */
    ACTION_EP0_STATUS_NOTIFY = 0x02000000,  /* call ep0_status_done after the status stage */
    ACTION_BULK_OUT_STALL = 0x20,
    ACTION_BULK_IN_WAIT = 0x100,            /* in_request: nothing to send now */
    ACTION_BULK_IN_STALL = 0x200,           /* halt the endpoint; a transfer in flight is left in the controller */
    ACTION_BULK_IN_HALT_CLEAR = 0x500,      /* end the transfer in flight, clear the halt and the data toggle */
    ACTION_BULK_COMPLETION_NOTIFY = 0x03000000,
};
enum {
    MODE_TETHER = 4,                /* usb_function_mode of a PC-shooting connection */
    COMPLETION_OWNER_CLASS = 3,     /* usb_bulk_in_completion_owner: the completion goes to in_done */
    TRANSFER_NORMAL = 1,            /* usb_endpoint_transfer_start: bulk data, one block */
    PHASE_SETUP = 1,                /* standard request handler: the setup stage */
    DEVICE_LENGTH = 18,
    DEVICE_PRODUCT_INDEX = 15,      /* iProduct */
    CONFIG_CAPACITY = 256,
    STRING_CAPACITY = 128,
    REQUEST_GET_STATUS = 0, REQUEST_CLEAR_FEATURE = 1, REQUEST_SET_FEATURE = 3,
    REQUEST_GET_INTERFACE = 10, REQUEST_SET_INTERFACE = 11,
};

struct usb_setup_record {           /* the setup packet with its 16-bit fields widened */
    uint8_t request_type, request, pad[2];
    uint32_t value, index, length;
};
struct usb_class_driver {
    uint32_t (*setup)(const struct usb_setup_record *setup, void **data, uint32_t *length);
    uint32_t (*ep0_data_done)(uint32_t short_or_error);
    uint32_t (*ep0_status_done)(uint32_t zero);
    uint32_t (*out_done)(void **buffer, uint32_t *length, uint32_t received);
    uint32_t (*out_followup)(uint32_t argument);
    uint32_t (*in_request)(void **buffer, uint32_t *length);
    uint32_t (*in_done)(uint32_t residual_nonzero);
    uint32_t (*interrupt_done)(uint32_t residual_nonzero);
};
struct usb_function_protocol {
    void (*transport_init)(void);
    void (*session_reset)(void);
    void (*open)(void);
    void (*close)(void);
    int32_t (*add_image)(uint32_t count, char **names, uint32_t *sizes, char **dates, uint32_t *array4,
                         uint16_t *formats);
    int32_t (*clear_image)(int32_t count, char **names);
    int32_t (*notify_dev_prop_changed)(uint32_t value);
    void *(*mode2_entry)(void);
};
struct usb_bulk_endpoints_info {
    uint8_t out_address, pad_01;
    uint16_t out_max_packet;
    uint32_t out_halted;
    uint8_t in_address, pad_09;
    uint16_t in_max_packet;
    uint32_t in_halted;
};
typedef uint32_t (*usb_standard_request_handler)(uint32_t phase, void **data, uint16_t *length);

extern const struct usb_class_driver *usb_ptp_class_driver_get(void);
extern const struct usb_function_protocol *usb_tether_protocol_get(void);
extern void usb_function_open_complete(uint32_t result);
extern void usb_device_descriptor_build(uint8_t **descriptor, uint16_t *length, uint32_t mode, uint32_t speed);
extern int32_t usb_configuration_descriptor_build(uint8_t **descriptor, uint16_t *length, uint32_t mode,
                                                  uint32_t speed, uint32_t index);
extern int32_t usb_string_descriptor_build(uint8_t **descriptor, uint16_t *length, uint32_t mode, uint32_t speed,
                                           uint32_t index);
extern int32_t usb_device_qualifier_descriptor_build(uint8_t **descriptor, uint16_t *length, uint32_t mode,
                                                     uint32_t speed);
extern int32_t usb_other_speed_descriptor_build(uint8_t **descriptor, uint16_t *length, uint32_t mode,
                                                uint32_t speed, uint32_t index);
extern uint32_t usb_request_get_status(uint32_t phase, void **data, uint16_t *length);
extern uint32_t usb_request_clear_feature(uint32_t phase, void **data, uint16_t *length);
extern uint32_t usb_request_set_feature(uint32_t phase, void **data, uint16_t *length);
extern uint32_t usb_request_get_interface(uint32_t phase, void **data, uint16_t *length);
extern uint32_t usb_request_set_interface(uint32_t phase, void **data, uint16_t *length);
extern const usb_standard_request_handler usb_standard_request_table[];
/* Stock's callers take whatever the body leaves in r0 and r1: both pass. */
extern uint64_t setp_get_body(uint32_t property, uint32_t index);
extern int32_t usb_bulk_endpoints_info(struct usb_bulk_endpoints_info *info);
extern void usb_endpoint_halt_clear(uint32_t physical_endpoint, uint32_t resource_index);
extern int32_t dcache_clean_invalidate_range(void *address, uint32_t size);
extern void usb_endpoint_transfer_start(uint32_t trb_type, void *buffer, uint32_t length, uint32_t physical_endpoint,
                                        uint32_t chain);
/* Stock call sites, one bl instruction each: where the function start-up
 * fetches the class driver and the tether protocol object, and where the
 * GET_DESCRIPTOR handler calls each descriptor builder. */
extern const char usb_function_class_driver_get_call[], usb_function_protocol_get_call[];
extern const char usb_get_descriptor_device_call[], usb_get_descriptor_configuration_call[];
extern const char usb_get_descriptor_string_call[], usb_get_descriptor_qualifier_call[];
extern const char usb_get_descriptor_other_speed_call[];
/* The one bl of stock's settings getter setp_get, to the routine that reads
 * the stored value; and the bl to setp_get with which stock reads the PC
 * connection mode for the value its menus show. */
extern const char setp_get_body_call[], setp_effective_get_connection_mode_call[];
extern volatile uint8_t usb_function_mode;
extern volatile uint8_t usb_cable_state;                /* 1 while a cable is in, whatever connection it became */
extern volatile uint32_t ui_keys_down;                   /* one bit per UI event code; the cable is one of them */
extern volatile uint32_t ui_pc_shooting_request;         /* what the UI last asked REC to set up ... */
extern volatile uint32_t ui_pc_shooting_state;           /* ... and what REC last answered it had */
extern volatile uint8_t ui_photo_to_card;               /* whether photos go to the card in a PC connection */
/* Tells the connected computer of a photo; returns 0. */
extern uint32_t ui_pc_photo_announce(uint32_t kept);
/* Has the recorder drop the oldest photo it keeps for the computer (0) or all
 * (1): one message to its task. UI task. */
extern void ui_pc_photo_release(uint32_t all);
/* Has the UI handle its current event again later. UI task. */
extern void ui_event_put_off(uint32_t replace);
/* Every call of ui_pc_photo_announce that has a photo, one bl instruction each,
 * and of ui_event_put_off for a photo that waits for a computer to connect. */
extern const char ui_pc_photo_announce_call_1[], ui_pc_photo_announce_call_2[], ui_pc_photo_announce_call_3[];
extern const char ui_pc_photo_put_off_call_1[], ui_pc_photo_put_off_call_2[], ui_pc_photo_put_off_call_3[];
extern volatile uint8_t usb_request_type;
extern volatile uint32_t usb_request_value, usb_request_index, usb_request_length;
extern uint8_t usb_request_reply_byte;
extern volatile uint8_t usb_bulk_in_completion_owner, usb_bulk_in_physical_endpoint, usb_bulk_in_continuation;
extern volatile uint8_t usb_bulk_in_resource_index;

static const struct FM_UsbFunction *offered;
static const struct FM_UsbFunction *function;   /* the function of this connection, or null: stock's */
static FM_UsbFunctionObject object_listener;
static uint8_t in_started;                      /* a transfer was started since the last completion */
static uint8_t product_index;
static uint8_t device[DEVICE_LENGTH], configuration[CONFIG_CAPACITY], product[STRING_CAPACITY];
static uint8_t status[2];                       /* the GET_STATUS reply; the second byte stays 0 */
static volatile uint8_t connection_wanted;      /* FM_UsbFunction_wantConnection */
static volatile uint8_t connection_answer;      /* the wish as it was before the current connection */
static volatile uint8_t connection_over;        /* a read has found the connection over, with a new wish waiting */

/* The connection is the function's: it claimed it when stock set the function
 * up, and this is still that tether connection. The class driver getter and
 * the request handlers also run for the card reader and the debug device,
 * where the mode differs and the protocol getter never ran. */
static int active(void)
{
    return function && usb_function_mode == MODE_TETHER;
}

void FM_UsbFunction_offer(const struct FM_UsbFunction *record)
{
    offered = record;
}

void FM_UsbFunction_onObject(FM_UsbFunctionObject listener)
{
    object_listener = listener;
}

/* The bulk IN endpoint can carry a transfer: the connection is the
 * function's, the host configured the camera and has not halted the endpoint. */
static int in_ready(struct usb_bulk_endpoints_info *info)
{
    return active() && usb_bulk_endpoints_info(info) == 0 && !info->in_halted;
}

uint32_t FM_UsbFunction_inMaxPacket(void)
{
    struct usb_bulk_endpoints_info info;
    return in_ready(&info) ? info.in_max_packet : 0;
}

/* The two calls and two bytes stock's event handler uses after its class
 * driver hands it a buffer. Never on a halted endpoint: the controller would
 * hold the transfer, and stock's halt clear does not end the transfer of an
 * endpoint it finds halted. */
int FM_UsbFunction_inStart(const void *buffer, uint32_t length)
{
    struct usb_bulk_endpoints_info info;
    if (!in_ready(&info))
        return 0;
    in_started = 1;
    dcache_clean_invalidate_range((void *)buffer, length);
    usb_endpoint_transfer_start(TRANSFER_NORMAL, (void *)buffer, length, usb_bulk_in_physical_endpoint, 0);
    usb_bulk_in_completion_owner = COMPLETION_OWNER_CLASS;
    usb_bulk_in_continuation = 0;       /* no stock remainder follows */
    return 1;
}

/* Class driver. Stock keeps the driver it fetched until it fetches the next
 * one, which is after the next connection's claim: every callback checks that
 * the connection is still the function's. */

static uint32_t class_setup(const struct usb_setup_record *record, void **data, uint32_t *length)
{
    struct FM_UsbFunctionSetup setup = {record->request_type, record->request, (uint16_t)record->value,
                                        (uint16_t)record->index, (uint16_t)record->length};
    if (!active())
        return ACTION_EP0_STALL;
    switch (function->setup(&setup, data, length)) {
    case FM_UsbFunctionReply_ACK:
        *length = 0;
        return ACTION_NONE;
    case FM_UsbFunctionReply_DATA_OUT:
        return ACTION_EP0_DATA_NOTIFY;
    case FM_UsbFunctionReply_DATA_IN:
        /* Stock sends *data, *length as the data stage of a device-to-host
         * request whenever the control endpoint is not stalled. The status
         * notice only calls class_nothing. */
        return ACTION_EP0_STATUS_NOTIFY;
    default:
        return ACTION_EP0_STALL;
    }
}

static uint32_t class_ep0_data_done(uint32_t short_or_error)
{
    if (short_or_error || !active())
        return ACTION_EP0_STALL;
    return function->data_received() ? ACTION_BULK_IN_HALT_CLEAR : ACTION_NONE;
}

static uint32_t class_nothing(uint32_t argument)
{
    (void)argument;
    return ACTION_NONE;
}

static uint32_t class_out_done(void **buffer, uint32_t *length, uint32_t received)
{
    (void)buffer;
    (void)length;
    (void)received;
    return ACTION_BULK_OUT_STALL;       /* the function has no bulk OUT traffic */
}

/* The host asked and no transfer is in flight. Transfers are started by the
 * function when it has data, so there is nothing to hand over here; stock
 * arms the controller to report the host again. This is the only answer the
 * function gives: a buffer handed over here is not sent while the endpoint is
 * halted (stock's event handler reads the halt after it applied the answer),
 * and a stall answer halts it and sends nothing. */
static uint32_t class_in_request(void **buffer, uint32_t *length)
{
    (void)buffer;
    (void)length;
    return ACTION_BULK_IN_WAIT;
}

static uint32_t class_in_done(uint32_t residual_nonzero)
{
    in_started = 0;
    if (!active())
        return ACTION_NONE;
    function->in_done(residual_nonzero != 0);
    return in_started ? ACTION_BULK_COMPLETION_NOTIFY : ACTION_NONE;
}

/* The connection the function can claim.
 *
 * Stock sets a tether connection up when its PC connection mode setting reads
 * as a tether mode at the cable plug, and its UI asks for the setting again
 * all through the connection (over 700 reads in 206 routines, every one
 * through setp_get). While the function wants the port, setp_get answers USB
 * TETHER SHOOTING AUTO for that one setting; every other read, and this one
 * otherwise, is stock's. The answer is made here and nowhere stored: the
 * settings bank, which stock saves, keeps the user's value, and the routines
 * that write a setting are not touched.
 *
 * One read keeps the stored value: the one behind the value stock's menus
 * show for the setting (setp_effective_get). The CONNECTION MODE row and its
 * list go on showing what the user chose, and a choice made in stock's list
 * meanwhile is stored by stock as always: it decides once the function no
 * longer wants the port.
 *
 * The answer never changes during a connection, as the setting itself cannot:
 * stock takes no other choice of it with a cable in. If it did, stock's UI
 * would take the cable that is in for a new one (a mode change posts "USB
 * cable in" when the setting is not a tether mode) and show its USB screen
 * over a live webcam. So a new wish waits while a cable is in, and after the
 * unplug until stock's UI has taken it and has left PC shooting: its end of a
 * tether connection reads the setting too, and never comes when that read
 * gives another kind of connection. The UI asks REC for PC shooting when it
 * takes the cable, and REC answers once a computer is there or the cable is
 * out: hence both words.
 *
 * It then applies at the second read that finds the connection over, not the
 * first. Stock's cable handler stores the cable a few instructions before it
 * reads USB debugging, which connection_changed may write, and a reader on
 * another core can fall between the two. The setting is read 90 times a
 * second in playback and over 700 in the shooting screen, and stock takes
 * 0.4 s to accept a new cable. */
enum {
    CONNECTION_MODE_PROPERTY = XP4_PC_CONNECTION_MODE_PROPERTY,
    CONNECTION_MODE_TETHER = XP4_PC_CONNECTION_MODE_USB_TETHER_AUTO,
    PC_SHOOTING_USB = XP4_UI_PC_SHOOTING_USB,
    PC_RECORD_PROPERTY = XP4_PC_SHOOTING_RECORD_PROPERTY,
    PC_RECORD_CARD_TOO = XP4_PC_SHOOTING_RECORD_CARD_TOO,
};

static int connection_up(void)
{
    return usb_cable_state || (ui_keys_down & 1u << XPP_MENU_USB_CABLE_KEY) ||
           ui_pc_shooting_request == PC_SHOOTING_USB || ui_pc_shooting_state == PC_SHOOTING_USB;
}

static int connection_answered(void)
{
    uint8_t wanted = connection_wanted;
    if (wanted == connection_answer)
        return wanted;
    if (connection_up()) {
        connection_over = 0;
    } else if (!connection_over) {
        connection_over = 1;
    } else {
        connection_over = 0;
        connection_answer = wanted;
        if (offered && offered->connection_changed)
            offered->connection_changed(wanted);
    }
    return connection_answer;
}

/* A photo during the function's connection.
 *
 * A PC-shooting connection has a setting for where photos go. It leaves the
 * factory as "to the computer only": the photo is not written to the card, and
 * the recorder keeps it, and is not done with it, until a computer has fetched
 * and deleted it. Nobody does that here, with a video host or with no computer
 * on the cable at all, and with the photo open the recorder answers no later
 * setting and no stop of live view.
 *
 * So for the function's connection the setting reads as "to the card as well".
 * Stock reads it in the routine that decides that photos go to the computer,
 * next to that decision, so the recorder never has the one without the other.
 * The answer is nowhere stored.
 *
 * The other half is the photo kept for the computer. The recorder reports each
 * one to the UI task, once the picture is ready. With a computer connected stock
 * announces it there; without one it puts the event off until a computer comes.
 * After the announcement, or in place of putting it off, the photo is dropped
 * here as stock does when a computer deletes it: one message to the recorder,
 * which drops the oldest photo that is ready, or does nothing without one. A
 * photo that did not go to the card is never dropped. The recorder drops none
 * while live view runs for a computer; the computer then has the control, and
 * the shutter button takes no photo.
 *
 * A wireless PC connection and every connection of stock's keep the setting
 * and their photos. */
static int own_pc_shooting(void)
{
    return connection_answer && ui_pc_shooting_request == PC_SHOOTING_USB;
}

/* Drops the photo, or returns 0 when it stays stock's. */
static int photo_drop(void)
{
    if (!own_pc_shooting() || ui_photo_to_card != XP4_UI_PHOTO_TO_CARD_TOO)
        return 0;
    ui_pc_photo_release(0);
    return 1;
}

static uint32_t photo_announce(uint32_t kept)
{
    uint32_t result = ui_pc_photo_announce(kept);
    if (kept)
        photo_drop();
    return result;
}
FM_HOOK_BL(ui_pc_photo_announce_call_1, photo_announce);
FM_HOOK_BL(ui_pc_photo_announce_call_2, photo_announce);
FM_HOOK_BL(ui_pc_photo_announce_call_3, photo_announce);

static void photo_put_off(uint32_t replace)
{
    if (!photo_drop())
        ui_event_put_off(replace);
}
FM_HOOK_BL(ui_pc_photo_put_off_call_1, photo_put_off);
FM_HOOK_BL(ui_pc_photo_put_off_call_2, photo_put_off);
FM_HOOK_BL(ui_pc_photo_put_off_call_3, photo_put_off);

static uint64_t setting_get(uint32_t property, uint32_t index)
{
    if (property == CONNECTION_MODE_PROPERTY && connection_answered())
        return CONNECTION_MODE_TETHER;
    if (property == PC_RECORD_PROPERTY && own_pc_shooting())
        return PC_RECORD_CARD_TOO;
    return setp_get_body(property, index);
}
FM_HOOK_BL(setp_get_body_call, setting_get);

static uint64_t shown_setting_get(uint32_t property, uint32_t index)
{
    return setp_get_body(property, index);
}
FM_HOOK_BL(setp_effective_get_connection_mode_call, shown_setting_get);

void FM_UsbFunction_wantConnection(int want)
{
    connection_wanted = want != 0;
    connection_over = 0;
    connection_answered();      /* with no connection up the wish applies now, at the second look */
    connection_answered();
}

static const struct usb_class_driver class_driver = {
    class_setup, class_ep0_data_done, class_nothing, class_out_done,
    class_nothing, class_in_request, class_in_done, class_nothing,
};

static const struct usb_class_driver *class_driver_get(void)
{
    return active() ? &class_driver : usb_ptp_class_driver_get();
}
FM_HOOK_BL(usb_function_class_driver_get_call, class_driver_get);

/* Protocol object of a tether connection. */

static void protocol_nothing(void)
{
}

/* The function start-up waits until the open reports back. Stock's own open
 * does so from the reply to its first service request. */
static void protocol_open(void)
{
    usb_function_open_complete(0);
}

/* The claim stands after a close: the class driver stays the function's
 * until stock sets the next connection up. */
static void protocol_close(void)
{
    if (function)
        function->closed();
}

static int32_t protocol_add_image(uint32_t count, char **names, uint32_t *sizes, char **dates, uint32_t *array4,
                                  uint16_t *formats)
{
    (void)dates;
    (void)array4;
    (void)formats;
    if (count && names && names[0] && object_listener)
        object_listener(names[0], sizes ? sizes[0] : 0);
    return 0;
}

static int32_t protocol_clear_image(int32_t count, char **names)
{
    (void)count;
    (void)names;
    return 0;
}

static int32_t protocol_notify(uint32_t value)
{
    (void)value;
    return 0;
}

static const struct usb_function_protocol protocol = {
    protocol_nothing, protocol_nothing, protocol_open, protocol_close,
    protocol_add_image, protocol_clear_image, protocol_notify, 0,
};

/* The first lookup stock makes when it sets a tether connection up, and it
 * makes none on a cable unplug: the claim is taken here, so one connection
 * never mixes the function with stock. */
static const struct usb_function_protocol *protocol_get(void)
{
    in_started = 0;
    product_index = 0;
    function = offered && offered->claim() ? offered : 0;
    return active() ? &protocol : usb_tether_protocol_get();
}
FM_HOOK_BL(usb_function_protocol_get_call, protocol_get);

/* What GET_DESCRIPTOR tells the host. */

static void device_build(uint8_t **descriptor, uint16_t *length, uint32_t mode, uint32_t speed)
{
    unsigned int i;
    usb_device_descriptor_build(descriptor, length, mode, speed);
    if (!active() || *length != DEVICE_LENGTH)
        return;
    for (i = 0; i < DEVICE_LENGTH; i++)
        device[i] = (*descriptor)[i];
    product_index = device[DEVICE_PRODUCT_INDEX];
    function->device(device);
    *descriptor = device;
}
FM_HOOK_BL(usb_get_descriptor_device_call, device_build);

static int32_t configuration_build(uint8_t **descriptor, uint16_t *length, uint32_t mode, uint32_t speed,
                                   uint32_t index)
{
    int32_t result = usb_configuration_descriptor_build(descriptor, length, mode, speed, index);
    uint32_t size;
    if (result || !active())
        return result;
    size = function->configuration(*descriptor, *length, product_index, configuration, sizeof configuration);
    if (!size)
        return result;
    *descriptor = configuration;
    *length = (uint16_t)size;
    return 0;
}
FM_HOOK_BL(usb_get_descriptor_configuration_call, configuration_build);

/* The product string is the one the device descriptor's iProduct names. */
static int32_t string_build(uint8_t **descriptor, uint16_t *length, uint32_t mode, uint32_t speed, uint32_t index)
{
    int32_t result = usb_string_descriptor_build(descriptor, length, mode, speed, index);
    uint32_t size;
    if (result || !active() || !product_index || (uint8_t)index != product_index)
        return result;
    size = function->product(product, sizeof product);
    if (!size)
        return result;
    *descriptor = product;
    *length = (uint16_t)size;
    return 0;
}
FM_HOOK_BL(usb_get_descriptor_string_call, string_build);

/* The function has one configuration for the speed in use: the qualifier and
 * the other-speed configuration are refused, which stock turns into a stall. */
static int32_t qualifier_build(uint8_t **descriptor, uint16_t *length, uint32_t mode, uint32_t speed)
{
    return active() ? 1 : usb_device_qualifier_descriptor_build(descriptor, length, mode, speed);
}
FM_HOOK_BL(usb_get_descriptor_qualifier_call, qualifier_build);

static int32_t other_speed_build(uint8_t **descriptor, uint16_t *length, uint32_t mode, uint32_t speed,
                                 uint32_t index)
{
    return active() ? 1 : usb_other_speed_descriptor_build(descriptor, length, mode, speed, index);
}
FM_HOOK_BL(usb_get_descriptor_other_speed_call, other_speed_build);

/* Standard requests stock cannot answer for the function. */

/* A request of the setup stage to the bulk IN endpoint, with wValue 0 (of the
 * feature requests: ENDPOINT_HALT). Stock's GET_STATUS, CLEAR_FEATURE and
 * SET_FEATURE handlers look an endpoint up by its number only and find bulk
 * OUT first, so for the bulk IN address they read, clear and set bulk OUT's
 * halt. */
static int in_endpoint_request(uint32_t phase, uint8_t type, uint32_t length, struct usb_bulk_endpoints_info *info)
{
    return active() && phase == PHASE_SETUP && usb_request_type == type && usb_request_value == 0 &&
           usb_request_length == length && usb_bulk_endpoints_info(info) == 0 &&
           (usb_request_index & 0xff) == info->in_address;
}

/* GET_STATUS of the bulk IN endpoint: its own halt. And of the function's
 * interfaces, which have no status bits: stock answers for interface 0 only. */
static uint32_t get_status(uint32_t phase, void **data, uint16_t *length)
{
    struct usb_bulk_endpoints_info info;
    if (in_endpoint_request(phase, 0x82, 2, &info))
        status[0] = info.in_halted != 0;
    else if (active() && phase == PHASE_SETUP && usb_request_type == 0x81 && usb_request_value == 0 &&
             usb_request_length == 2 && usb_request_index < function->interface_count &&
             usb_bulk_endpoints_info(&info) == 0)
        status[0] = 0;
    else
        return usb_request_get_status(phase, data, length);
    *data = status;
    *length = 2;
    return ACTION_NONE;
}
FM_HOOK_PTR((unsigned int)usb_standard_request_table + 4 * REQUEST_GET_STATUS, get_status, usb_request_get_status,
            FM_PHASE_STARTUP);

/* SET_FEATURE(ENDPOINT_HALT) on the bulk IN endpoint. The function is told as
 * for a reset, and the endpoint answers STALL until the host clears the halt
 * or sets the interface or the configuration again. Stock's stall action
 * leaves a transfer in flight in the controller; its halt clear is the stock
 * routine that ends one, so that runs first. */
static uint32_t set_feature(uint32_t phase, void **data, uint16_t *length)
{
    struct usb_bulk_endpoints_info info;
    if (!in_endpoint_request(phase, 0x02, 0, &info))
        return usb_request_set_feature(phase, data, length);
    *length = 0;
    if (info.in_halted)
        return ACTION_NONE;
    function->in_reset();
    usb_endpoint_halt_clear(usb_bulk_in_physical_endpoint, usb_bulk_in_resource_index);
    return ACTION_BULK_IN_STALL;
}
FM_HOOK_PTR((unsigned int)usb_standard_request_table + 4 * REQUEST_SET_FEATURE, set_feature, usb_request_set_feature,
            FM_PHASE_STARTUP);

/* CLEAR_FEATURE(ENDPOINT_HALT) on the bulk IN endpoint: the halt and the data
 * toggle are cleared and a transfer in flight is ended. A host also sends it
 * to an endpoint that is not halted, to stop a bulk stream. */
static uint32_t clear_feature(uint32_t phase, void **data, uint16_t *length)
{
    struct usb_bulk_endpoints_info info;
    if (in_endpoint_request(phase, 0x02, 0, &info)) {
        *length = 0;
        function->in_reset();
        return ACTION_BULK_IN_HALT_CLEAR;
    }
    return usb_request_clear_feature(phase, data, length);
}
FM_HOOK_PTR((unsigned int)usb_standard_request_table + 4 * REQUEST_CLEAR_FEATURE, clear_feature,
            usb_request_clear_feature, FM_PHASE_STARTUP);

/* SET_INTERFACE to alternate setting 0 of one of the function's interfaces.
 * Stock accepts interface 0 only. */
static uint32_t set_interface(uint32_t phase, void **data, uint16_t *length)
{
    if (active() && phase == PHASE_SETUP && usb_request_type == 0x01 && usb_request_value == 0 &&
        usb_request_index < function->interface_count) {
        *length = 0;
        if (usb_request_index != function->in_interface)
            return ACTION_NONE;
        function->in_reset();
        return ACTION_BULK_IN_HALT_CLEAR;
    }
    return usb_request_set_interface(phase, data, length);
}
FM_HOOK_PTR((unsigned int)usb_standard_request_table + 4 * REQUEST_SET_INTERFACE, set_interface,
            usb_request_set_interface, FM_PHASE_STARTUP);

static uint32_t get_interface(uint32_t phase, void **data, uint16_t *length)
{
    if (active() && phase == PHASE_SETUP && usb_request_type == 0x81 &&
        usb_request_index < function->interface_count) {
        usb_request_reply_byte = 0;
        *data = &usb_request_reply_byte;
        *length = 1;
        return ACTION_NONE;
    }
    return usb_request_get_interface(phase, data, length);
}
FM_HOOK_PTR((unsigned int)usb_standard_request_table + 4 * REQUEST_GET_INTERFACE, get_interface,
            usb_request_get_interface, FM_PHASE_STARTUP);
