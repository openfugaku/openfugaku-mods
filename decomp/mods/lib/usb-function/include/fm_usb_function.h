#ifndef FM_USB_FUNCTION_H
#define FM_USB_FUNCTION_H

#include <stdint.h>

/* A USB device function of a mod's own on the camera's USB port.
 *
 * The camera keeps its USB controller, its endpoints and the standard
 * requests. For a cable connection the offered function claims, the host is
 * shown the function's descriptors and the function answers the class
 * requests and sends on the bulk IN endpoint. A connection it does not claim
 * is stock's, unchanged. Every callback but connection_changed runs on the
 * camera's USB task, one at a time, and may call the operations below. */

struct FM_UsbFunctionSetup {
    uint8_t request_type;       /* bmRequestType */
    uint8_t request;            /* bRequest */
    uint16_t value, index, length;
};

enum FM_UsbFunctionReply {
    FM_UsbFunctionReply_ACK = 0,    /* no data stage */
    FM_UsbFunctionReply_STALL,
    FM_UsbFunctionReply_DATA_OUT,   /* receive *length bytes into *data, then data_received */
    FM_UsbFunctionReply_DATA_IN,    /* send *length bytes from *data */
};

struct FM_UsbFunction {
    uint8_t interface_count;    /* interfaces the configuration declares, each with alternate setting 0 only */
    uint8_t in_interface;       /* the interface the bulk IN endpoint belongs to */
    /* Asked when the camera starts a USB connection this function can take,
     * before the host sees anything. Nonzero: the connection is the
     * function's. The answer holds until the next connection. Whatever the
     * last connection left is void: no transfer runs and no request is open. */
    int (*claim)(void);
    /* The camera closed the function. Nothing more is asked or told. */
    void (*closed)(void);
    /* `descriptor` holds the camera's own 18-byte device descriptor: change
     * what the function needs. */
    void (*device)(uint8_t *descriptor);
    /* Write the function's configuration descriptor to `out`, given the
     * camera's own for the current speed, and return its length; 0 keeps the
     * camera's. The camera's endpoints stay as its own descriptor declares
     * them, so the function's endpoint descriptors are copies of those.
     * `product_string` is the index of the string descriptor that `product`
     * answers, for a descriptor that names the function by it. It is 0 until
     * the host has read this connection's device descriptor, which names the
     * index; hosts read that descriptor first. */
    uint32_t (*configuration)(const uint8_t *stock, uint32_t stock_length, uint8_t product_string, uint8_t *out,
                              uint32_t capacity);
    /* Write the product string descriptor to `out` and return its length. 0
     * keeps the camera's. */
    uint32_t (*product)(uint8_t *out, uint32_t capacity);
    /* A class or vendor request on the control endpoint. */
    enum FM_UsbFunctionReply (*setup)(const struct FM_UsbFunctionSetup *setup, void **data, uint32_t *length);
    /* The data stage of FM_UsbFunctionReply_DATA_OUT arrived. Nonzero: a bulk
     * IN transfer the function started is void and is ended. */
    int (*data_received)(void);
    /* The host reset or halted the bulk IN endpoint: it cleared or set its
     * halt, or set the endpoint's interface again. A transfer in flight is
     * ended; in_done may not follow. Whether the endpoint is halted now is
     * FM_UsbFunction_inMaxPacket's to say. */
    void (*in_reset)(void);
    /* A transfer started with FM_UsbFunction_inStart finished; `cut`: the
     * host did not take all of it. */
    void (*in_done)(int cut);
    /* From now on the camera sets connections up as the last
     * FM_UsbFunction_wantConnection asked: `wanted`. No connection is up and
     * the next has not begun, so what else decides the next connection is
     * changed here. Called once per change, from wantConnection itself or,
     * after a connection, from whichever of the camera's tasks notices its
     * end: it must be short, wait for nothing and bear being called by two
     * tasks at once. May be null. */
    void (*connection_changed)(int wanted);
};

/* Offer `function` for the connections that follow; null withdraws it. The
 * record stays the caller's and must remain valid while offered. */
void FM_UsbFunction_offer(const struct FM_UsbFunction *function);

/* Nonzero: from the next cable plug on, the camera sets up the kind of
 * connection the offered function can claim, whatever connection the user has
 * chosen in the camera's settings. 0: the user's choice decides again. Only
 * the running camera is told: the user's setting is not written, the camera
 * saves it unchanged, and after power-off it decides as before. The user can
 * still change the setting in the camera's own list; the new choice decides
 * once this is 0 again. With a cable in, whatever connection it became, the
 * camera is told after the unplug: a connection that is up stays what it is,
 * for the computer and for the camera's own screens. */
void FM_UsbFunction_wantConnection(int want);

/* The bulk IN endpoint's max packet size at the connection's speed, or 0
 * while the endpoint cannot carry a transfer: the host has not configured the
 * camera, or has halted the endpoint and not cleared the halt. */
uint32_t FM_UsbFunction_inMaxPacket(void);

/* Start one bulk IN transfer of `length` bytes from `buffer` without waiting
 * for the host to ask. One transfer at a time: the next after in_done. Every
 * transfer of a payload but the last is a multiple of the max packet size.
 * The memory stays valid and unchanged until in_done. 0: nothing was started,
 * because the connection is not the function's or FM_UsbFunction_inMaxPacket
 * is 0. */
int FM_UsbFunction_inStart(const void *buffer, uint32_t length);

/* The camera tells the connected function when it has a new object for the
 * host: its name and its size in bytes. One listener; null removes it. The
 * name is valid during the call only. */
typedef void (*FM_UsbFunctionObject)(const char *name, uint32_t bytes);
void FM_UsbFunction_onObject(FM_UsbFunctionObject listener);

#endif
