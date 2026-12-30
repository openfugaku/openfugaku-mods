/* XPP volatile FF80 debug entry, driven by the Fn IMAGE SIZE action.
 *
 * One Fn press in unplugged REC flips the live configuration byte F7 from 0 to 1
 * through the stock RAM-only configuration setter. After a native debug session
 * has been closed and the cable unplugged, one more press restores it to 0; a
 * completed restore is terminal until power-off.
 *
 * The stock IMAGE SIZE request does not run: the entry replaces the branch's
 * first instruction, runs the toggle and resumes the native handler's return
 * with r4 = 0, the native zero result. Every refusal answers the same way, so
 * the IMAGE SIZE menu does not open. Non-REC entries return before any private
 * or external write, the ordinary call stack aside. All stock bindings are
 * target symbols; this file holds no firmware address, only ABI constants (the
 * F7 index, the REC mode value and bit masks).
 *
 * An earlier camera trial observed sixteen hook entries for one physical press;
 * the state machine therefore treats a completed enable as a refusal for every
 * repeat entry while the connection class is still 0, and only a completed debug
 * connection's class 3 followed by the unplugged guards can restore.
 */
#include <stdint.h>

#include "x70mod.h"

enum {
    USB_DEBUG_XT20_F7_INDEX = 0xF7,   /* configuration-store index of F7 */
    USB_DEBUG_XT20_MODE_REC = 3,      /* one-byte UI/DSC mode value */
    USB_DEBUG_XT20_PHYSICAL_VBUS_BIT = 0x4000,  /* GPIO bank 1 input, bit 14 */
    USB_DEBUG_XT20_DEBOUNCED_VBUS_BIT = 0x1,    /* native debounced VBUS bit 0 */
    USB_DEBUG_XT20_NATIVE_STATE = 2,  /* driver and context state when disconnected */
    USB_DEBUG_XT20_CLASS_ENABLE = 0,  /* USB context class on a cold unplugged boot */
    USB_DEBUG_XT20_CLASS_RESTORE = 3  /* class marker a closed debug session leaves */
};

/* Private phase words. 0 idle, 1 enabled, 2 restored (terminal), 3 fault (terminal). */
enum usb_debug_xt20_phase {
    USB_DEBUG_XT20_IDLE = 0,
    USB_DEBUG_XT20_ENABLED = 1,
    USB_DEBUG_XT20_RESTORED = 2,
    USB_DEBUG_XT20_FAULT = 3
};

/* Refusal reasons; 1..9 keep the documented values of the earlier trial. */
enum usb_debug_xt20_reason {
    USB_DEBUG_XT20_REASON_NONE = 0,
    USB_DEBUG_XT20_REASON_TERMINAL = 1,
    USB_DEBUG_XT20_REASON_PHYSICAL_VBUS = 2,
    USB_DEBUG_XT20_REASON_DEBOUNCED_VBUS = 3,
    USB_DEBUG_XT20_REASON_DRIVER_STATE = 4,
    USB_DEBUG_XT20_REASON_CONTEXT_STATE = 5,
    USB_DEBUG_XT20_REASON_CONTEXT_CLASS = 6,
    USB_DEBUG_XT20_REASON_CACHE_POINTER = 7,
    USB_DEBUG_XT20_REASON_F7_COMPARE = 8,
    USB_DEBUG_XT20_REASON_CABLE_DECISION = 9,
    USB_DEBUG_XT20_REASON_READBACK_FAULT = 10
};

struct usb_debug_xt20_state {
    uint32_t phase;
    uint32_t attempts;
    uint32_t refusals;
    uint32_t reason;
    uint32_t original_f7;
    uint32_t changes;
};

#ifndef XPP_USB_DEBUG_FN_IMAGE_SIZE_WORD
#define XPP_USB_DEBUG_FN_IMAGE_SIZE_WORD 0xe3a00006
#endif
#ifdef XPP_USB_DEBUG_CONTEXT_CLASS_BYTE
typedef uint8_t usb_debug_context_class;
#else
typedef uint32_t usb_debug_context_class;
#endif

/* Stock bindings from the selected firmware manifest. */
extern unsigned char xt20_usb_debug_mode_byte[];
extern unsigned int xt20_usb_debug_cfg_pointer_cell[];
extern char xt20_usb_debug_expected_cache[];
extern unsigned int xt20_usb_debug_physical_vbus[];
extern unsigned int xt20_usb_debug_debounced_vbus[];
extern unsigned short xt20_usb_debug_driver_state[];
extern unsigned char xt20_usb_debug_context_state[];
extern unsigned char xt20_usb_debug_cable_decision[];
extern unsigned char xt20_usb_debug_context_class[];
extern unsigned char xt20_usb_debug_cfg_get(unsigned int index);
extern void xt20_usb_debug_cfg_set_ram(unsigned int index, unsigned int value);

/* The IMAGE SIZE branch (replaced by an instruction hook, see below) and the
 * native return the entry resumes with, both supplied as target symbols. */
extern char xt20_usb_debug_fn_image_size_site[];
extern char xt20_usb_debug_fn_return[];

void usb_debug_xt20_entry(void); /* entry.S */

volatile struct usb_debug_xt20_state usb_debug_xt20_state;

static uint32_t refuse(uint32_t reason)
{
    usb_debug_xt20_state.reason = reason;
    usb_debug_xt20_state.refusals = usb_debug_xt20_state.refusals + 1;
    return 0;
}

int usb_debug_xt20_toggle(void)
{
    uint32_t phase;

    /* No private or external write for any non-REC mode. */
    if (*(volatile unsigned char *)xt20_usb_debug_mode_byte != USB_DEBUG_XT20_MODE_REC) {
        return 0;
    }
    usb_debug_xt20_state.attempts = usb_debug_xt20_state.attempts + 1;
    phase = usb_debug_xt20_state.phase;

    /* A completed restore and a failed readback are terminal; enable is not. */
    if (phase >= USB_DEBUG_XT20_RESTORED) {
        return refuse(USB_DEBUG_XT20_REASON_TERMINAL);
    }
    if (*(volatile unsigned int *)xt20_usb_debug_physical_vbus
            & USB_DEBUG_XT20_PHYSICAL_VBUS_BIT) {
        return refuse(USB_DEBUG_XT20_REASON_PHYSICAL_VBUS);
    }
    if (*(volatile unsigned int *)xt20_usb_debug_debounced_vbus
            & USB_DEBUG_XT20_DEBOUNCED_VBUS_BIT) {
        return refuse(USB_DEBUG_XT20_REASON_DEBOUNCED_VBUS);
    }
    if (*(volatile unsigned short *)xt20_usb_debug_driver_state != USB_DEBUG_XT20_NATIVE_STATE) {
        return refuse(USB_DEBUG_XT20_REASON_DRIVER_STATE);
    }
    if (*(volatile unsigned char *)xt20_usb_debug_context_state != USB_DEBUG_XT20_NATIVE_STATE) {
        return refuse(USB_DEBUG_XT20_REASON_CONTEXT_STATE);
    }
    if (*(volatile unsigned char *)xt20_usb_debug_cable_decision != 0) {
        return refuse(USB_DEBUG_XT20_REASON_CABLE_DECISION);
    }
    {
        uint32_t klass = *(const volatile usb_debug_context_class *)xt20_usb_debug_context_class;

        if (phase == USB_DEBUG_XT20_IDLE
                ? klass != USB_DEBUG_XT20_CLASS_ENABLE
                : klass != USB_DEBUG_XT20_CLASS_RESTORE) {
            return refuse(USB_DEBUG_XT20_REASON_CONTEXT_CLASS);
        }
    }
    if (*(volatile unsigned int *)xt20_usb_debug_cfg_pointer_cell
            != (uint32_t)(uintptr_t)xt20_usb_debug_expected_cache) {
        return refuse(USB_DEBUG_XT20_REASON_CACHE_POINTER);
    }
    /* The native getter must still hold this phase's value; never toggle blind. */
    if (xt20_usb_debug_cfg_get(USB_DEBUG_XT20_F7_INDEX) != phase) {
        return refuse(USB_DEBUG_XT20_REASON_F7_COMPARE);
    }
    {
        uint32_t target = phase ^ 1;

        xt20_usb_debug_cfg_set_ram(USB_DEBUG_XT20_F7_INDEX, target);
        __asm__ volatile ("dmb sy" ::: "memory");
        if (xt20_usb_debug_cfg_get(USB_DEBUG_XT20_F7_INDEX) != target) {
            usb_debug_xt20_state.phase = USB_DEBUG_XT20_FAULT;
            return refuse(USB_DEBUG_XT20_REASON_READBACK_FAULT);
        }
        if (phase == USB_DEBUG_XT20_IDLE) {
            usb_debug_xt20_state.original_f7 = phase;
        }
        usb_debug_xt20_state.changes = usb_debug_xt20_state.changes + 1;
        usb_debug_xt20_state.reason = USB_DEBUG_XT20_REASON_NONE;
        usb_debug_xt20_state.phase = phase + 1;
    }
    return 0;
}

/* The IMAGE SIZE request is bypassed: the entry answers the action with the
 * native zero result r4 = 0, so the stock IMAGE SIZE branch does not run. */
FM_HOOK_INSN(xt20_usb_debug_fn_image_size_site, usb_debug_xt20_entry,
              XPP_USB_DEBUG_FN_IMAGE_SIZE_WORD);
