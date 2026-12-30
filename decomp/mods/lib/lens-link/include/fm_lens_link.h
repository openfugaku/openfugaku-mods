#ifndef FM_LENS_LINK_H
#define FM_LENS_LINK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "fm_event.h"
#include "fm_lens_observation.h"

enum FM_LensLinkHook {
    FM_LENS_IDENTIFY = 1u << 0,
    FM_LENS_STARTUP_PAGE = 1u << 1,
    FM_LENS_STATUS_POLL = 1u << 2,
    FM_LENS_STATUS_REPLY = 1u << 3,
    FM_LENS_FINISH_PREPARATION = 1u << 4
};

enum FM_LensLinkEvent {
    FM_LENS_LINK_IDENTIFIED, FM_LENS_LINK_ENDED,
    FM_LENS_LINK_STARTUP, FM_LENS_LINK_STATUS
};

struct FM_LensLinkDecision {
    uint32_t fixes;          /* On identification: requested link hooks. */
    bool page_accepted;      /* On startup: the private page is ready to send. */
};

/* All buffers and decision storage are borrowed for this call. No subscriber
 * runs under the link lock. Several tasks may deliver different occurrences.
 * The mount and sample references qualify any side effects. */
struct FM_LensLinkPolicy {
    enum FM_LensLinkEvent kind;
    FM_LensMount mount;
    const char *firmware_id;
    const uint8_t *identity;
    size_t identity_length;
    uint32_t hooks;
    uint8_t *page;
    size_t page_length;
    const uint8_t *reply;
    size_t reply_length;
    bool reply_ok;
    FM_ReportedAperture aperture;
    struct FM_LensLinkDecision *decision;
};
FM_EVENT(FM_LensLinkPolicy, FM_EVENT_TASK, none, 0, 0);

/* Zero when policy cannot be admitted. */
uint32_t FM_LensLink_hooks(void);
bool FM_LensLink_mountCurrent(FM_LensMount mount);
/* False for no identity or a short destination. On short destination, size
 * returns the required length, and no bytes are written. */
bool FM_LensLink_readIdentity(FM_LensMount *mount, uint8_t *bytes,
                              size_t capacity, size_t *size);

#endif
