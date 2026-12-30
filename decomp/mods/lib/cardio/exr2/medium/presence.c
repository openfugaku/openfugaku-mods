/* EXR II: stock's debounced SD card contact and its storage device selection. */
#include "../../include/fm_cardio_provider.h"
#include "../include/fm_cardio_exr2.h"
#include "x70mod.h"
#include "medium.h"
#include "cardio_exr2_medium_target.generated.h"

extern int key_release_event(unsigned int key);
extern int key_initialize_state(int (*notify)(void *), unsigned int options);
extern void storage_open_workspace(void), storage_close_request(void);

/* Bits 0 and 1 hold physical presence and selected device; upper bits are
 * the revision. A single atomic word makes queries coherent across tasks. */
X70_SHARED static volatile unsigned int card_state;     /* mounted: only once the medium is decided */
X70_SHARED static volatile int presence_active;

int FM_CardioProvider_reportsRemovals(void) { return presence_active; }

/* Stock selected its storage device and has not released it. */
int FM_CardioExr2_selected(void)
{
    const volatile int *context = FM_CARDIO_EXR2_CONTEXT;
    return context != 0 && FM_CardioExr2_isSdCard(context[FM_CARDIO_EXR2_PRESENCE]);
}

int FM_CardioProvider_present(void) { return FM_CardioExr2_selected() && FM_CardioMedium_decided(); }

/* The debounced level of stock's SD card contact (key table, key 0x10). */
static unsigned int detect_contact(void)
{
    return *(volatile unsigned char *)CARDIO_EXR2_MEDIUM_SD_CARD_DETECT_STATE_ADDRESS != 0;
}

/* A runtime install finds the key scanner running. On an image boot this runs
 * before any task: the record is still zero, and key_scanner_initialized
 * publishes the SD card that was in at power-on. */
static void initialize_card_state(void)
{
    unsigned int present = detect_contact();
    unsigned int selected = FM_CardioExr2_selected() && FM_CardioMedium_mounted();
    card_state = present | (selected << 1);
    presence_active = 1;
}
FM_ON(FM_BootSettings, initialize_card_state);

FM_CardState FM_cardState(void)
{
    unsigned int value = card_state;
    FM_CardState result = { value & 1, (value & 3) == 3, value >> 2 };
    return result;
}

static void update_card_state(unsigned int mask, unsigned int bits)
{
    unsigned int old, next, visible_old, visible_next;
    do {
        old = card_state;
        next = (old & ~mask) | bits;
        visible_old = (old & 1) | (((old & 3) == 3) << 1);
        visible_next = (next & 1) | (((next & 3) == 3) << 1);
        if (visible_old != visible_next)
            next += 4;
        if (next == old)
            return;
    } while (!__sync_bool_compare_and_swap(&card_state, old, next));
    if (visible_old != visible_next)
        FM_CardChanged_emit();
}

/* The mount ends with it: an SD card that is put in again waits for stock's
 * next opening. */
static void contact_opened(void)
{
    FM_CardioMedium_removed();
    update_card_state(3, 0);
}

/* key_initialize_state stores an SD card present at power-on straight into its
 * record, with no 0x10 event. Publish the record as that function returns,
 * before the scanner's first pass can send an edge. */
static void key_scanner_initialized(void)
{
    const unsigned int present = detect_contact();
    /* Also runs after a sleep: the SD card may have been taken out meanwhile. */
    if (present) update_card_state(1, 1);
    else if (card_state & 1) contact_opened();
}
int cardio_key_initialize_stock(int (*notify)(void *), unsigned int options);
static int cardio_key_initialize(int (*notify)(void *), unsigned int options)
{
    const int status = cardio_key_initialize_stock(notify, options);
    key_scanner_initialized();
    return status;
}
__asm__(".pushsection .text.cardio_key_initialize_stock,\"ax\"\n"
        ".arm\n.balign 4\n.global cardio_key_initialize_stock\n"
        ".type cardio_key_initialize_stock,%function\n"
        "cardio_key_initialize_stock:\n"
        "stmdb sp!,{r4-r7,r11,lr}\n"
        "b key_initialize_state+4\n"
        ".size cardio_key_initialize_stock,.-cardio_key_initialize_stock\n.popsection\n");
FM_HOOK_INSN((unsigned int)&key_initialize_state, cardio_key_initialize, 0xe92d48f0);

int cardio_key_release_stock(unsigned int key);
static int cardio_key_release(unsigned int key)
{
    if (key == 0x90) {
        contact_opened();
    } else if (key == 0x10) {
        update_card_state(1, 1);
    }
    return cardio_key_release_stock(key);
}
__asm__(".pushsection .text.cardio_key_release_stock,\"ax\"\n"
        ".arm\n.balign 4\n.global cardio_key_release_stock\n"
        ".type cardio_key_release_stock,%function\n"
        "cardio_key_release_stock:\n"
        "stmdb sp!,{r4,r5,r11,lr}\n"
        "b key_release_event+4\n"
        ".size cardio_key_release_stock,.-cardio_key_release_stock\n.popsection\n");
FM_HOOK_INSN((unsigned int)&key_release_event, cardio_key_release, 0xe92d4830);

void cardio_storage_closed(void)
{
    FM_CardioMedium_closed();
    update_card_state(2, 0);
}

void cardio_storage_opening(void)
{
    FM_CardioExr2_releaseEndedFiles();
    FM_CardioMedium_opening();
    update_card_state(2, 0);
}

void cardio_storage_opened(int device)
{
    if (FM_CardioExr2_isSdCard(device) && FM_CardioMedium_mounted()) FM_CardioMedium_ready();
}

void FM_CardioMedium_ready(void)
{
    update_card_state(2, 2);
    /* Stock may have closed storage since the decision. */
    if (!FM_CardioMedium_decided()) update_card_state(2, 0);
}

/* To open the workspace, stock clears it (device 0), stores the device, and only
 * then initializes the SD card, which reads its identity, and the file system.
 * All that time the device word names an SD card. So a mount is reported once
 * fs_initialize_volume_boot has returned. The session before it ends at the
 * store of a close, and before the workspace is cleared: stock also opens it
 * again without a close.
 * Execute each verified stock instruction first. Preserve the live registers and
 * condition flags while publishing the resulting device selection. The type and
 * size let the load phase check follow the thunk's own calls; without them it
 * reads the thunk as part of whichever function is linked before it. */
#define DEVICE_THUNK(name, instruction, report, continuation) \
    extern void name(void); \
    __asm__(".pushsection .text." #name ",\"ax\"\n.arm\n.balign 4\n" \
            ".global " #name "\n.type " #name ",%function\n" #name ":\n" instruction "\n" \
            "push {r0-r3,r12,lr}\nmrs r12,cpsr\npush {r12,lr}\n" \
            report "\n" \
            "pop {r12,lr}\nmsr cpsr_f,r12\npop {r0-r3,r12,lr}\n" \
            "b " continuation "\n.size " #name ",.-" #name "\n.popsection\n")
DEVICE_THUNK(cardio_workspace_opened, "mov r1,#0", "mov r0,r10\nbl cardio_storage_opened",
             "storage_open_workspace+0x2a4");
DEVICE_THUNK(cardio_workspace_opening, "mov r1,#0", "bl cardio_storage_opening", "storage_open_workspace+0xc0");
DEVICE_THUNK(cardio_close_store, "str r2,[r3,#0x114]", "bl cardio_storage_closed", "storage_close_request+0x58");
FM_HOOK_INSN((unsigned int)&storage_open_workspace + 0xbc, cardio_workspace_opening, 0xe3a01000);
FM_HOOK_INSN((unsigned int)&storage_open_workspace + 0x2a0, cardio_workspace_opened, 0xe3a01000);
FM_HOOK_INSN((unsigned int)&storage_close_request + 0x54, cardio_close_store, 0xe5832114);
