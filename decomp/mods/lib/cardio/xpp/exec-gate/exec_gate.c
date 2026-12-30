/* cardio/exec-gate: lib/cardio's execution gate for every open it submits and for worker-owned file deletion
 * (XPP_CARDIO_EXEC_GATE; a body whose target header defines it selects this in its wiring).
 *
 * Why: the open export only queues the open (x100f-212 0x9637f4 with wait 0); mediamsg forwards it and the media task
 * runs it later, so a check on the calling task can be stale by the time stock creates or truncates the file (a
 * capture or OFF in between). Here lib/cardio decides again at the open's execution: a checked write's proceed, and
 * the default gate (no shot on) for every other open of its own; a refused ordinary open is submitted again later.
 *
 * Where: dispatch_receive_message (unit 5) copies every received packet's payload out of the pool block with
 * `bl app_copy_bytes` (+XPP_CARDIO_EXEC_COPY_AT); its caller then frees the block and the receiving task acts on
 * the copy. The media task receives this way (storage_media_main 0x9685dc -> 0x968584) and calls the open handler
 * (0x958da4, table 0x988248 entry 0) on that copy straight after, with no other step between. So the hook is the
 * execution point; the handler and everything below it sit in rt-8f0, which no SD card word may patch.
 *
 * What, on every receive of every task (a payload copy, then 2 compares on the fast path):
 * - only a request 0x137f (open) addressed to the media queue (header byte 3, set by mediamsg's forward 0x967d48);
 * - mediamsg forwards an open with its own completion callback (0x967c30) in the payload and keeps the caller's in
 *   0x9c065c until it returns (it forwards nothing else meanwhile); a packet sent to media directly would carry the
 *   caller's own. lib/cardio answers for its own checked-write opens only (FM_CardioXpp_openExecuting).
 * - refused: the copy's mode byte (+0x38) becomes 0xff. The handler then skips the write-class folder step (modes
 *   1..3 only) and its open core 0x966e00 fails it in the switch's default (0x13, reported as status 8 by 0x9650f8,
 *   with no diagnostic report) before fs_open: the fs slot and handle mapping it took are freed, the completion token
 *   released, callback(8, 0). Nothing reaches the card. lib/cardio ends the job CANCELED.
 * - a worker-owned delete that loses its request bank or medium completes
 *   with a deferred refusal. The receiving task's request type becomes
 *   zero, the media dispatch table's terminator, so it runs no handler.
 *   Other delete packets keep the original copy and payload.
 * Cost (media path, every received packet): one copy as before plus a few loads; at most a bank scan and proceed (which only
 * reads memory) for lib/cardio's own checked opens.
 *
 * Porting: a body needs the point where its media/storage task dequeues an open before acting on it, the open
 * request id, the payload's mode byte and how its message router passes the caller's callback; the rest
 * (bank_checked, executing, the CANCELED mapping in ../execution.c) is target-neutral.
 */
#include "../include/fm_cardio_xpp_state.h"

#ifndef XPP_CARDIO_EXEC_GATE
#error "cardio/exec-gate needs the target's XPP_CARDIO_EXEC_GATE addresses"
#endif

void app_copy_bytes(void *destination, const void *source, unsigned int count);
extern char dispatch_receive_message[];

#if defined(XPP_CARDIO_WORKER) && defined(XPP_CARDIO_DELETE)
static int delete_packet(const volatile unsigned char *header, unsigned int count)
{
    return *(const volatile unsigned short *)header == XPP_CARDIO_DELETE_REQUEST &&
        count == XPP_CARDIO_DELETE_PAYLOAD_BYTES;
}
#endif

static int __attribute__((used)) exec_gate_interested(void *destination, const void *source, unsigned int count)
{
    const volatile unsigned char *header = (const volatile unsigned char *)source - 8;
    (void)destination;
#if defined(XPP_CARDIO_WORKER) && defined(XPP_CARDIO_DELETE)
    if (delete_packet(header, count))
        return header[3] == *(const volatile unsigned char *)XPP_CARDIO_MEDIA_QUEUE &&
            !FM_CardioXpp_deleteExecuting((const void *)(unsigned long)*(const volatile unsigned int *)source);
#endif
    return *(const volatile unsigned short *)header == XPP_CARDIO_OPEN_REQUEST &&
        count > XPP_CARDIO_OPEN_MODE &&
        header[3] == *(const volatile unsigned char *)XPP_CARDIO_MEDIA_QUEUE;
}

static void __attribute__((used)) exec_gate_copy(void *destination, const void *source, unsigned int count,
                                               unsigned short *received_type)
{
    const volatile unsigned char *header = (const volatile unsigned char *)source - 8;
    volatile unsigned char *payload = destination;
    unsigned int callback;
    (void)received_type;
#if defined(XPP_CARDIO_WORKER) && defined(XPP_CARDIO_DELETE)
    if (delete_packet(header, count)) {
        void (*complete)(int) = (void (*)(int))(unsigned long)*(const volatile unsigned int *)source;
        *received_type = 0;
        complete(FM_CARDIO_WRITES_REFUSED);
        return;
    }
#endif
    app_copy_bytes(destination, source, count);
    if (*(const volatile unsigned short *)header != XPP_CARDIO_OPEN_REQUEST || count <= XPP_CARDIO_OPEN_MODE ||
        header[3] != *(const volatile unsigned char *)XPP_CARDIO_MEDIA_QUEUE)
        return;
    callback = *(volatile unsigned int *)payload;
    if (callback == XPP_CARDIO_MEDIAMSG_OPEN_DONE) callback = *(const volatile unsigned int *)XPP_CARDIO_MEDIAMSG_CALLBACK;
    if (!FM_CardioXpp_openExecuting((const void *)callback))
        payload[XPP_CARDIO_OPEN_MODE] = 0xff;
}

/* Unrelated native message copies retain their exact native caller frame.
 * The development audit verifies this BX, original arguments, SP, LR and
 * target before ending the hook activity. No persistent-write exemption is
 * needed for the stock flash task's ordinary copies. */
FM_ARM32_THUNK __attribute__((used)) static void exec_gate_entry(void)
{
    __asm__ volatile(
        "push {r0-r3, r12, lr}\n"
        "bl exec_gate_interested\n"
        "cmp r0, #0\n"
        "pop {r0-r3, r12, lr}\n"
#if defined(XPP_CARDIO_WORKER) && defined(XPP_CARDIO_DELETE)
        /* r4 is the receiver's header; the native BL's r0 is its payload. */
        "movne r3, r4\n"
#endif
        "bne exec_gate_copy\n"
        "ldr r12, =app_copy_bytes\n"
        ".global FM_cardio_exec_copy_tail\n"
        "FM_cardio_exec_copy_tail:\n"
        "bx r12\n");
}
FM_HOOK_BL((unsigned int)dispatch_receive_message + XPP_CARDIO_EXEC_COPY_AT, exec_gate_entry);

#ifdef XPP_CARDIO_BATCH
extern char dispatch_release_message_call[];
extern void dispatch_release_message_block(void);

/* This call follows every successful receive, including zero-length packets.
 * Observe the packet before stock releases its block, even between Cardio
 * jobs: foreign idle traffic must revoke an earlier continuation grant. */
FM_ARM32_THUNK __attribute__((used)) static void FM_Cardio_observeMediaMessage(void)
{
    __asm__ volatile(
        "push {r0-r3, r12, lr}\n"
        "bl FM_CardioXpp_noteMediaMessage\n"
        "pop {r0-r3, r12, lr}\n"
        "ldr r12, =dispatch_release_message_block\n"
        ".global FM_cardio_release_message_tail\n"
        "FM_cardio_release_message_tail:\n"
        "bx r12\n");
}
X70MOD_RECORD(X70MOD_KIND_BL, &dispatch_release_message_call, &FM_Cardio_observeMediaMessage,
              FM_STOCK_WORD(dispatch_release_message_call), "Cardio media ownership observation");
#endif

