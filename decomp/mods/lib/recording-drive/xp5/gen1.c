/* X-Processor 5 recording drive: the USB 3 link at 5 Gbps and a working xHCI soft retry (NOTES.md, "Gen 1 link"
 * and "Soft retry"). The four task-side hooks are the thunks in arch/aarch64/retry.S. */
#include <stdint.h>

#include "api.h"
#include "fm_hook.h"
#include "recording_drive_xp5.h"

#define XHCI FM_RecordingDriveXp5_XHCI
#define GSNPSID (XHCI + 0xc120)
#define PIPECTL (XHCI + 0xc2c0)
#define LLUCTL (XHCI + 0xd024)
#define DOORBELL(slot) ((volatile uint32_t *)(XHCI + 0x2000 + 4 * (uint64_t)(slot)))

enum {
    PIPECTL_SUSPHY = 1u << 17,      /* GUSB3PIPECTL.SUSPENDENABLE */
    LLUCTL_FORCE_GEN1 = 1u << 10,   /* LLUCTL.FORCE_GEN1, DWC_usb31 only */
    CODE_SUCCESS = 1,
    CODE_TRANSACTION = 4,
    TRB_LINK = 6,
    TRB_TOGGLE = 2,
    RESET_ENDPOINT = 0x3800,        /* TRB type 14 */
    PRESERVE = 0x200,               /* Transfer State Preserve */
    SET_DEQUEUE = 0x4000,           /* TRB type 16 */
    RETRIES = 3,
};
#define TRB_LENGTH ((1u << 17) - 1)
#define RESIDUE ((1u << 24) - 1)

static void barrier(void) { __asm__ volatile("dmb sy" ::: "memory"); }

/* Entry observer on usbh_xhci_run (after the controller reset, before USBCMD = Run): no USB 3 suspend PHY, and on
 * DWC_usb31 (ID 0x3331, 0x3332) the link held at Gen 1. The camera's port trains to 10 Gbps with a bridge that then
 * aborts bulk OUT transfers with transaction errors; at 5 Gbps they do not occur. */
static void gen1_link(void)
{
    if (FM_RecordingDriveXp5_mapped(PIPECTL)) {
        volatile uint32_t *pipe = (volatile uint32_t *)PIPECTL;
        *pipe &= ~PIPECTL_SUSPHY;
    }
    if (FM_RecordingDriveXp5_mapped(GSNPSID) && FM_RecordingDriveXp5_mapped(LLUCTL)) {
        uint32_t ip = *(volatile uint32_t *)GSNPSID >> 16;
        if (ip == 0x3331 || ip == 0x3332)
            *(volatile uint32_t *)LLUCTL |= LLUCTL_FORCE_GEN1;
    }
    barrier();
}
FM_HOOK_ENTRY_OBSERVER(usbh_xhci_run, gen1_link);

/* A transaction error on a bulk endpoint halts it, and stock then fails the transfer. The soft retry resets the
 * endpoint with Transfer State Preserve, sets its dequeue pointer back to the failed TRB and rings the doorbell
 * again, up to three times per endpoint. Phases: 0 idle, 1 reset sent, 2 dequeue sent, 3 restarted. */
static struct {
    uint32_t phase, slot, dci, stream, done, cycle;
    uint64_t device, trb;
    uint8_t tries[32];
} retry;

static void command(uint32_t d0, uint32_t d1, uint32_t d2, uint32_t d3)
{
    uint64_t at = usbh_command_ring_enqueue;
    volatile uint32_t *trb = (volatile uint32_t *)at, *next = trb + 4;
    uint32_t cycle = usbh_command_ring_cycle;
    trb[0] = d0;
    trb[1] = d1;
    trb[2] = d2;
    trb[3] = d3 | cycle;
    uint32_t link = next[3];
    if (((link >> 10) & 0x3f) == TRB_LINK) {
        next[3] = (link & ~0x11u) | cycle;
        if (link & TRB_TOGGLE)
            usbh_command_ring_cycle = cycle ^ 1;
        usbh_command_ring_enqueue = ((uint64_t)next[1] << 32 | next[0]) & ~0xful;
    } else {
        usbh_command_ring_enqueue = at + 16;
    }
    barrier();
    *DOORBELL(0) = 0;
}

static uint64_t endpoint(uint64_t device, uint32_t dci) { return device + (uint64_t)(dci - 2) * 0xb0; }

/* Gives up: completes the pending TD with the transaction error, as stock would have. */
static void give_up(void)
{
    uint64_t ep = endpoint(retry.device, retry.dci);
    uint64_t *td = (uint64_t *)(ep + 0xa8 + (uint64_t)retry.stream * 0x18);
    uint32_t total = *(volatile uint32_t *)(ep + (uint64_t)retry.stream * 0x18 + 0xbc);
    retry.tries[retry.dci] = 0;
    retry.phase = 0;
    if (*(volatile uint64_t *)td)
        usbh_td_complete(td, usbh_completion_error(CODE_TRANSACTION), total - retry.done);
}

/* Transfer event in usbh_task_main (+0x858). 1: the event is handled, skip stock. */
uint64_t FM_RecordingDriveXp5_transferEvent(uint32_t code, uint64_t device, uint32_t dci_minus_2, uint32_t stream,
                                            const uint8_t *message, uint32_t done, uint64_t trb)
{
    uint32_t dci = dci_minus_2 + 2, slot = message[0x28];
    code &= 0xff;
    if (dci >= 32)
        return 0;
    if (code == CODE_SUCCESS) {
        if (retry.phase == 3 && dci == retry.dci) {
            if (stream == retry.stream) {
                retry.tries[dci] = 0;
                retry.phase = 0;
            }
        } else {
            retry.tries[dci] = 0;
        }
        return 0;
    }
    if (code != CODE_TRANSACTION)
        return 0;
    if (retry.phase == 1 || retry.phase == 2 || (retry.phase == 3 && (dci != retry.dci || stream != retry.stream)))
        return 0;
    uint64_t at = trb & ~0xful;
    uint32_t length = *(volatile uint32_t *)(at + 8) & TRB_LENGTH;
    uint32_t residue = *(const volatile uint32_t *)(message + 0x24) & RESIDUE;
    if (residue != length) {
        /* Partly transferred: stock fails the transfer; a restart of this endpoint is over. */
        if (retry.phase == 3) {
            retry.tries[dci] = 0;
            retry.phase = 0;
        }
        return 0;
    }
    if (retry.tries[dci] >= RETRIES) {
        retry.tries[dci] = 0;
        retry.phase = 0;
        return 0;
    }
    retry.slot = slot;
    retry.dci = dci;
    retry.stream = stream;
    retry.done = done;
    retry.device = device;
    retry.trb = at;
    retry.cycle = *(volatile uint32_t *)(at + 12) & 1;
    retry.tries[dci]++;
    command(0, 0, 0, (dci & 0x1f) << 16 | slot << 24 | RESET_ENDPOINT | PRESERVE);
    retry.phase = 1;
    return 1;
}

/* Reset Endpoint completion in usbh_task_main (+0x440); control is the command TRB's dword 3. */
uint64_t FM_RecordingDriveXp5_resetDone(uint32_t control, const uint8_t *message)
{
    uint32_t code = message[0x20], slot = message[0x28], dci = (control >> 16) & 0x1f;
    if (!(retry.phase == 1 && (control & PRESERVE) && slot == retry.slot && dci == retry.dci))
        return (control & PRESERVE) ? 1 : 0;
    if (code != CODE_SUCCESS) {
        give_up();
        return 1;
    }
    uint32_t stream_context = retry.stream ? 2 : 0;
    command((uint32_t)retry.trb | stream_context | retry.cycle, (uint32_t)(retry.trb >> 32), retry.stream << 16,
            retry.slot << 24 | (retry.dci & 0x1f) << 16 | SET_DEQUEUE);
    retry.phase = 2;
    return 1;
}

/* Set TR Dequeue completion in usbh_task_main (+0x3e8). */
uint64_t FM_RecordingDriveXp5_dequeueDone(uint32_t control, const uint8_t *message)
{
    uint32_t code = message[0x20], slot = message[0x28], dci = (control >> 16) & 0x1f;
    const volatile uint32_t *words = (const volatile uint32_t *)message;
    uint64_t pointer = ((uint64_t)words[5] << 32 | words[4]) & ~0xful;
    if (!(retry.phase == 2 && slot == retry.slot && dci == retry.dci && pointer == retry.trb))
        return 0;
    if (code != CODE_SUCCESS) {
        give_up();
        return 1;
    }
    uint64_t ep = endpoint(retry.device, retry.dci);
    uint32_t streams = *(volatile uint32_t *)(ep + 0x84), last = streams > 64 ? 64 : streams;
    retry.phase = 3;
    barrier();
    *DOORBELL(retry.slot) = retry.dci | retry.stream << 16;
    for (uint32_t i = 1; i <= last; i++)
        if (i != retry.stream && *(volatile uint64_t *)(ep + 0xa8 + (uint64_t)i * 0x18))
            *DOORBELL(retry.slot) = retry.dci | i << 16;
    return 1;
}

/* Transfer event without a TD in usbh_task_main (+0x71c): a failed restart gives up. */
void FM_RecordingDriveXp5_strayEvent(uint32_t type, const uint8_t *message)
{
    uint32_t code = message[0x20], dci = message[0x29], slot = message[0x28];
    if (type == 0 && retry.phase == 3 && dci == retry.dci && slot == retry.slot && code != CODE_SUCCESS)
        give_up();
}
