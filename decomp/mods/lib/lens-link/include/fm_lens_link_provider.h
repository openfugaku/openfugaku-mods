#ifndef FM_LENS_LINK_PROVIDER_H
#define FM_LENS_LINK_PROVIDER_H

#include "fm_lens_link.h"

/* Larger identities are unavailable on this contract version. Never truncate
 * a received identity for matching. Enlarge this bound for a verified port. */
enum { FM_LENS_LINK_IDENTITY_CAPACITY = 32 };

/* Platform-owned zero-initialized storage shared by all participating tasks. */
struct FM_LensLinkState {
    FM_LensMount mount;
    uint8_t identity[FM_LENS_LINK_IDENTITY_CAPACITY];
    size_t identity_length;
    uint32_t requested, active, page_revision;
    uint32_t sample_sequence, native_sample;
    bool sample_valid, pending, pending_current;
};
struct FM_LensLinkState *FM_LensLinkProvider_state(void);
unsigned int FM_LensLinkProvider_enter(void);
void FM_LensLinkProvider_leave(unsigned int token);
uint32_t FM_LensLinkProvider_hooks(void);
const char *FM_LensLinkProvider_firmwareId(void);

/* Inbound from checked link hooks. identified() denotes a fresh verified
 * identity transfer. Repeated pages of another transfer are not identities. */
void FM_LensLink_reset(void);
void FM_LensLink_identified(const uint8_t *bytes, size_t size);
bool FM_LensLink_startupPage(uint8_t *private_copy, size_t size);
bool FM_LensLink_shouldPoll(void);
bool FM_LensLink_shouldCompletePreparation(void);

/* A single ordered stock request slot. Call begin immediately at submission.
 * Every reserved slot must receive exactly one completion or confirmed cancel.
 * Keep the old reservation across a reset until stock drains its callback.
 * A provider permitting multiple indistinguishable outstanding requests cannot
 * advertise this hook. A stock call that cannot enqueue must release its slot. */
bool FM_LensLink_beginStatus(void);
void FM_LensLink_endStatus(bool reply_ok, const uint8_t *reply, size_t size,
                           bool aperture_valid, uint32_t native_value);

/* For a platform metering adapter only. Apply/read a native value under the
 * same lock as invalidation. The visitor must be bounded, must not call stock
 * or reenter the service, and must not retain pointers to provider storage. */
bool FM_LensLink_visitSample(FM_ReportedAperture sample,
                             void (*visit)(uint32_t, void *), void *context);
/* Once exposure opts in for this mount, resolve its current observation at
 * each bound query, including while delivery of a newer sample is in flight. */
bool FM_LensLink_visitLatest(FM_LensMount mount,
                             void (*visit)(uint32_t, void *), void *context);
#endif
