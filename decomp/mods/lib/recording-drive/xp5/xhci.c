/* X-Processor 5 recording drive: the xHCI interrupt path of the stock USB host stack (NOTES.md, "xHCI interrupt").
 * The interrupt handler is replaced as a whole; the UsbhTSK re-enable is the thunk in arch/aarch64/reenable.S. */
#include <stdint.h>

#include "api.h"
#include "fm_hook.h"
#include "recording_drive_xp5.h"

/* Patched inside only, never called here. */
extern void usbh_alarm(void);

#define XHCI FM_RecordingDriveXp5_XHCI
#define USBSTS ((volatile uint32_t *)(XHCI + 0x24))
#define IMAN ((volatile uint32_t *)(XHCI + 0x1020))
#define ERSTBA ((volatile uint32_t *)(XHCI + 0x1030))
#define ERDP ((volatile uint32_t *)(XHCI + 0x1038))

enum {
    IMAN_PENDING = 1,               /* IP, write one to clear */
    IMAN_ENABLE = 2,                /* IE */
    USBSTS_EVENT = 0x18,            /* EINT | PCD, write one to clear */
    ERDP_BUSY = 8,                  /* EHB, write one to clear */
    TRB_TRANSFER = 0x20,
    TRB_COMMAND = 0x21,
    TRB_PORT = 0x22,
};
#define RESIDUE ((1u << 24) - 1)  /* transfer length / completion parameter, bits 0..23 of dword 2 */

/* The interrupter register the re-enable thunk writes; ERDP is 0x18 above it. */
const unsigned long FM_RecordingDriveXp5_interrupter = XHCI + 0x1020;

/* Moves ERDP past the event; busy: also clear EHB. */
static void dequeue(uint64_t event, int busy)
{
    uint64_t erst = (uint64_t)ERSTBA[0] | (uint64_t)ERSTBA[1] << 32;
    uint32_t segment = usbh_event_ring_segment;
    volatile uint32_t *entry = (volatile uint32_t *)(erst + ((uint64_t)segment << 4));
    uint64_t base = (uint64_t)entry[0] | (uint64_t)entry[1] << 32;
    uint32_t size = entry[2] & 0xffff;
    uint64_t next = event + 16;
    if (next >= base + ((uint64_t)size << 4)) {
        if (segment != 0xffff)
            usbh_event_ring_cycle ^= 1;
        usbh_event_ring_segment = 0;
        volatile uint32_t *first = (volatile uint32_t *)erst;
        next = (uint64_t)first[0] | (uint64_t)first[1] << 32;
    }
    ERDP[0] = ((uint32_t)next & ~0xfu) | (busy ? ERDP_BUSY : 0);
    ERDP[1] = (uint32_t)(next >> 32);
}

/* Replaces usbh_xhci_isr. Stock posts to UsbhTSK before it disables IMAN.IE and moves ERDP (a race with the task on
 * the other core), clears EHB while IE is 0, and on an unknown TRB or an empty message pool disables the interrupter
 * without posting anything, which stops all USB traffic. Here: the message is filled in the stock layout, IP is
 * cleared and IE disabled, ERDP moved with EHB left set, and only then the message is posted; the task's re-enable
 * (the thunk) clears EHB before it sets IE. Unknown events and an empty pool keep IE set and clear EHB. */
static void xhci_interrupt(void)
{
    uint64_t event = usbh_xhci_event_peek();
    if (!event) {
        *IMAN = IMAN_PENDING | IMAN_ENABLE;
        *USBSTS = USBSTS_EVENT;
        return;
    }
    volatile uint32_t *trb = (volatile uint32_t *)event;
    uint32_t d0 = trb[0], d1 = trb[1], d2 = trb[2], d3 = trb[3];
    uint32_t type = (d3 >> 10) & 0x3f;
    uint32_t *message = 0;
    if (type == TRB_TRANSFER || type == TRB_COMMAND || type == TRB_PORT)
        message = usbh_msg_alloc(1);
    if (!message) {
        *IMAN = IMAN_PENDING | IMAN_ENABLE;
        *USBSTS = USBSTS_EVENT;
        dequeue(event, 1);
        return;
    }
    uint8_t *bytes = (uint8_t *)message;
    if (type == TRB_TRANSFER) {
        message[0] = 2;
        message[4] = d0;
        message[5] = d1;
        uint64_t pointer = ((uint64_t)d0 | (uint64_t)d1 << 32) & ~0xful;
        message[6] = pointer ? *(volatile uint32_t *)(pointer + 8) : 0;
        message[7] = pointer ? *(volatile uint32_t *)(pointer + 12) : 0;
        bytes[0x20] = (uint8_t)(d2 >> 24);
        message[9] = d2 & RESIDUE;
        bytes[0x28] = (uint8_t)(d3 >> 24);
        bytes[0x29] = (uint8_t)((d3 >> 16) & 0x1f);
    } else if (type == TRB_COMMAND) {
        message[0] = 1;
        volatile uint32_t *command = (volatile uint32_t *)(((uint64_t)d0 | (uint64_t)d1 << 32) & ~0xful);
        message[4] = command[0];
        message[5] = command[1];
        message[6] = command[2];
        message[7] = command[3];
        bytes[0x20] = (uint8_t)(d2 >> 24);
        message[9] = d2 & RESIDUE;
        bytes[0x28] = (uint8_t)(d3 >> 24);
        bytes[0x29] = (uint8_t)(d3 >> 16);
    } else {
        message[0] = 0;
        bytes[0x10] = (uint8_t)(d0 >> 24);
        bytes[0x11] = (uint8_t)(d2 >> 24);
    }
    *IMAN = IMAN_PENDING;
    *USBSTS = USBSTS_EVENT;
    dequeue(event, 0);
    __asm__ volatile("dsb sy" ::: "memory");
    usbh_task_post(message);
}
FM_HOOK_ENTRY(usbh_xhci_isr, xhci_interrupt);

/* UsbhAlm disables the interrupter with IMAN &= ~2, which writes back a pending IP = 1 and so clears it: write IE 0
 * with IP 0 instead (`and w1, w1, #~2` becomes `mov w1, #0`). */
FM_HOOK_CODE_WORD((unsigned long)&usbh_alarm + 0x28, 0x52800001u, 0x121e7821u);
