/* Private native request carrier for the XPP/XP4 HIGHLIGHT policy.
 * Addresses are selected by target bindings; offsets and evidence are in
 * lib/exposure/xpp/added-photometry/README.md.
 */
/* Soft-float profiles (X-Processor 4) already keep VFP out; GCC 7.3.1 lacks the pragma. */
#ifndef __SOFTFP__
#pragma GCC target ("general-regs-only")
#endif
#include <stdint.h>

#include "fm_hook.h"
#include "x70_metering.h"
#include "FM_metering_xpp.h"
#include "FM_metering_xpp_layout.h"

extern const volatile unsigned char ui_mode[];
extern char metering_capture_history[], metering_process_history[];
extern char metering_private_ram_limit[];
extern unsigned char *metering_request_copy(unsigned char *destination,
                                            const unsigned char *source,
                                            unsigned int bytes);

enum {
    CAPTURE_REQUEST_BYTES = XPP_METERING_CAPTURE_REQUEST_BYTES,
    PROCESS_REQUEST_BYTES = XPP_METERING_PROCESS_REQUEST_BYTES,
    CAPTURE_PHOTOMETRY_OFFSET = XPP_METERING_CAPTURE_PHOTOMETRY,
    PROCESS_PHOTOMETRY_OFFSET = XPP_METERING_PROCESS_PHOTOMETRY,
    NATIVE_PHOTOMETRY_COUNT = 4
};

enum { NATIVE_MULTI = 0, NATIVE_SPOT = 1 };
volatile unsigned int FM_metering_xpp_process_copy_calls;
volatile unsigned int FM_metering_xpp_process_copy_scoped;
volatile unsigned int FM_metering_xpp_process_copy_accepted;
volatile unsigned int FM_metering_xpp_preview_complete_windows;
volatile int FM_metering_xpp_preview_normalization = -1;

static int in_private_range(uintptr_t start, unsigned int bytes, uintptr_t limit)
{
    return start && bytes && limit && start < limit && bytes <= limit - start;
}

static int disjoint_ranges(uintptr_t destination, uintptr_t source, unsigned int bytes)
{
    uintptr_t destination_end = destination + bytes;
    uintptr_t source_end = source + bytes;
    return destination_end <= source || source_end <= destination;
}

static int accepted_copy(const unsigned char *destination,
                         const unsigned char *source,
                         unsigned int bytes,
                         unsigned int expected_bytes,
                         unsigned int photometry_offset,
                         struct FM_queue_tag *tag)
{
    uintptr_t destination_address = (uintptr_t)destination;
    uintptr_t source_address = (uintptr_t)source;
    uintptr_t limit = (uintptr_t)metering_private_ram_limit;
    unsigned int native_photometry;

    if (!FM_metering_xpp_policy_available() || bytes != expected_bytes || !tag ||
        !in_private_range(destination_address, bytes, limit) ||
        !in_private_range(source_address, bytes, limit) ||
        !disjoint_ranges(destination_address, source_address, bytes))
        return 0;

    native_photometry = destination[photometry_offset];
    if (native_photometry >= NATIVE_PHOTOMETRY_COUNT ||
        !(tag->flags & METERING_JOB_FLAGS) || !metering_needs_grid(tag->flags))
        return 0;
    return 1;
}

unsigned char *FM_metering_xpp_capture_copy(unsigned char *destination,
                                           const unsigned char *source,
                                           unsigned int bytes)
{
    struct FM_queue_tag tag;
    unsigned char *copied = metering_request_copy(destination, source, bytes);

    if (copied && FM_metering_xpp_capture_request(&tag) &&
        accepted_copy(copied, source, bytes, CAPTURE_REQUEST_BYTES,
                      CAPTURE_PHOTOMETRY_OFFSET, &tag) &&
        copied[CAPTURE_PHOTOMETRY_OFFSET] != 0)
        copied[CAPTURE_PHOTOMETRY_OFFSET] = 0;
    return copied;
}

unsigned char *FM_metering_xpp_process_copy(unsigned char *destination,
                                           const unsigned char *source,
                                           unsigned int bytes)
{
    struct FM_queue_tag tag;
    unsigned char *copied = metering_request_copy(destination, source, bytes);

    ++FM_metering_xpp_process_copy_calls;
    if (copied && FM_metering_xpp_processing_request(&tag)) {
        ++FM_metering_xpp_process_copy_scoped;
        if (accepted_copy(copied, source, bytes, PROCESS_REQUEST_BYTES,
                          PROCESS_PHOTOMETRY_OFFSET, &tag)) {
            unsigned int history_mode = NATIVE_MULTI;
            short history[FM_METERING_HISTORY_CELLS];
            int complete = (tag.flags & METERING_JOB_FLAGS) &&
                FM_metering_xpp_history(history, 0, 0, &history_mode) &&
                history_mode == NATIVE_MULTI;
            ++FM_metering_xpp_process_copy_accepted;
            /* Highlight uses SPOT's live-brightness normalization only after
             * the complete unclipped window exists. Until then keep Multi. */
            copied[PROCESS_PHOTOMETRY_OFFSET] = complete ? NATIVE_SPOT : NATIVE_MULTI;
            FM_metering_xpp_preview_normalization = copied[PROCESS_PHOTOMETRY_OFFSET];
            if (complete) ++FM_metering_xpp_preview_complete_windows;
        }
    }
    return copied;
}

/* Preserve the native call frame outside REC. These gates tail-call the
 * original helper with its incoming LR and r0-r2, without touching the stack.
 */
__attribute__((naked, used)) void FM_metering_xpp_capture_copy_entry(void)
{
    __asm__ volatile("movw ip,:lower16:ui_mode\n"
                     "movt ip,:upper16:ui_mode\n"
                     "ldrb ip,[ip]\n"
                     "cmp ip,#3\n"
                     "bne metering_request_copy\n"
                     "b FM_metering_xpp_capture_copy");
}
FM_HOOK_BL((unsigned int)metering_capture_history + XPP_METERING_CAPTURE_COPY_CALL,
            FM_metering_xpp_capture_copy_entry);

__attribute__((naked, used)) void FM_metering_xpp_process_copy_entry(void)
{
    __asm__ volatile("movw ip,:lower16:ui_mode\n"
                     "movt ip,:upper16:ui_mode\n"
                     "ldrb ip,[ip]\n"
                     "cmp ip,#3\n"
                     "bne metering_request_copy\n"
                     "b FM_metering_xpp_process_copy");
}
FM_HOOK_BL((unsigned int)metering_process_history + XPP_METERING_PROCESS_COPY_CALL,
            FM_metering_xpp_process_copy_entry);
