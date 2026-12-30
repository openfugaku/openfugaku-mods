#include "x70mod.h"
#include "x70mod_target.h"
#include "gen/lens_link_xpp_target.generated.h"
#include "fm_critical_sections.h"
#include "fm_event.h"
#include "fm_lens_observation.h"
#include "../../../include/fm_lens_link_provider.h"

extern volatile uint8_t lens_compat_link_state[];
extern volatile uint8_t lens_compat_lens_state[];
extern unsigned int lens_aperture_code_class(unsigned int code);
extern unsigned int lens_link_submit_status(const uint8_t *arguments, void *callback);
extern unsigned int lens_compat_reply_site(unsigned int status, const uint8_t *reply);
void FM_LensLinkXpp_reply(unsigned int status, const uint8_t *reply);

static struct FM_LensLinkState link_state X70_SHARED;
static FM_CriticalLock link_lock X70_SHARED;
static bool identity_seen X70_SHARED;
static uint32_t reset_revision X70_SHARED;
/* The stock link task submits one startup page at a time. Keep the clone
 * alive until its queued write has completed; never modify stock storage. */
static uint8_t body_page[128] X70_SHARED;
static bool page_borrowed X70_SHARED;

struct FM_LensLinkState *FM_LensLinkProvider_state(void) { return &link_state; }
unsigned int FM_LensLinkProvider_enter(void) { return FM_Critical_lock(&link_lock); }
void FM_LensLinkProvider_leave(unsigned int token) { FM_Critical_unlock(&link_lock, token); }
uint32_t FM_LensLinkProvider_hooks(void)
{
    return FM_LENS_IDENTIFY | FM_LENS_STARTUP_PAGE | FM_LENS_STATUS_POLL |
           FM_LENS_STATUS_REPLY | FM_LENS_FINISH_PREPARATION;
}
const char *FM_LensLinkProvider_firmwareId(void) { return X70MOD_TARGET_FIRMWARE; }

void FM_LensLinkXpp_reset(void)
{
    unsigned int token = FM_LensLinkProvider_enter();
    identity_seen = false;
    ++reset_revision;
    FM_LensLinkProvider_leave(token);
    FM_LensLink_reset();
}

static unsigned int read_halfword(const volatile uint8_t *p)
{
    return p[0] | ((unsigned int)p[1] << 8);
}

void FM_LensLinkXpp_capture(void)
{
    const volatile uint8_t *native = lens_compat_link_state;
    unsigned int kind = native[LENS_LINK_XPP_LENS_LINK_REPLY_KIND_OFFSET];
    if (kind == 0x0e) {
        FM_LensLinkXpp_reset();
        return;
    }
    if (kind != 0x14 || native[LENS_LINK_XPP_LENS_LINK_REPLY_STATUS_OFFSET] ||
        read_halfword(native + LENS_LINK_XPP_LENS_LINK_REPLY_RESULT_OFFSET))
        return;
    uintptr_t address = 0;
    for (unsigned int i = 0; i < sizeof address; ++i)
        address |= (uintptr_t)native[LENS_LINK_XPP_LENS_LINK_REPLY_PAGE_OFFSET + i] << (8 * i);
    if (!address)
        return;
    uint8_t identity[16];
    unsigned int token = FM_LensLinkProvider_enter();
    if (identity_seen) {
        FM_LensLinkProvider_leave(token);
        return;
    }
    const volatile uint8_t *page = (const volatile uint8_t *)address;
    for (unsigned int i = 0; i < sizeof identity; ++i)
        identity[i] = page[i];
    identity_seen = true;
    uint32_t revision = reset_revision;
    FM_LensLinkProvider_leave(token);
    FM_LensLink_identified(identity, sizeof identity);
    token = FM_LensLinkProvider_enter();
    bool raced_reset = revision != reset_revision;
    FM_LensLinkProvider_leave(token);
    if (raced_reset)
        FM_LensLink_reset();
}

const uint8_t *FM_LensLinkXpp_startup(const uint8_t *page)
{
    if (!page) {
        (void)FM_LensLink_startupPage(0, 0);
        return page;
    }
    unsigned int token = FM_LensLinkProvider_enter();
    bool reserved = !page_borrowed;
    if (reserved)
        page_borrowed = true;
    FM_LensLinkProvider_leave(token);
    if (!reserved) {
        (void)FM_LensLink_startupPage(0, 0);
        return page;
    }
    for (unsigned int i = 0; i < sizeof body_page; ++i)
        body_page[i] = ((const volatile uint8_t *)page)[i];
    if (FM_LensLink_startupPage(body_page, sizeof body_page))
        return body_page;
    token = FM_LensLinkProvider_enter();
    page_borrowed = false;
    FM_LensLinkProvider_leave(token);
    return page;
}

void FM_LensLinkXpp_startupComplete(void)
{
    unsigned int token = FM_LensLinkProvider_enter();
    page_borrowed = false;
    FM_LensLinkProvider_leave(token);
}

extern unsigned int lens_link_startup_complete_site(unsigned int status, const void *reply);
unsigned int FM_LensLinkXpp_startupBorrowedComplete(unsigned int status, const void *reply)
{
    FM_LensLinkXpp_startupComplete();
    return lens_link_startup_complete_site(status, reply);
}

void *FM_LensLinkXpp_startupCallback(const uint8_t *request, void *callback)
{
    uintptr_t page = 0;
    for (unsigned int i = 0; i < sizeof page; ++i)
        page |= (uintptr_t)request[4 + i] << (8 * i);
    return page == (uintptr_t)body_page && callback == (void *)lens_link_startup_complete_site
        ? (void *)FM_LensLinkXpp_startupBorrowedComplete : callback;
}
void FM_LensLinkXpp_startupSubmitResult(unsigned int result, const void *callback)
{
    if (result && callback == (const void *)FM_LensLinkXpp_startupBorrowedComplete)
        FM_LensLinkXpp_startupComplete();
}

unsigned int FM_LensLinkXpp_statusComplete(unsigned int status, const uint8_t *reply)
{
    FM_LensLinkXpp_reply(status, reply);
    return lens_compat_reply_site(status, reply);
}

uint64_t FM_LensLinkXpp_submit(const uint8_t *arguments, void *callback)
{
    unsigned int token = FM_LensLinkProvider_enter();
    bool observe = (link_state.active & FM_LENS_STATUS_REPLY) &&
                   callback == (void *)lens_compat_reply_site;
    FM_LensLinkProvider_leave(token);
    /* Only an active profile borrows the observation slot and changes the
     * callback. An unmatched native request keeps its ordinary concurrency. */
    if (observe && !FM_LensLink_beginStatus())
        return 0;
    unsigned int result = lens_link_submit_status(arguments,
        observe ? (void *)FM_LensLinkXpp_statusComplete : callback);
    return ((uint64_t)1 << 32) | result;
}

void FM_LensLinkXpp_submitResult(unsigned int result, const void *callback)
{
    /* The checked enqueue result precedes stock error reporting. No callback
     * will drain a failed enqueue; release only our callback reservation. */
    if (result && callback == (const void *)FM_LensLinkXpp_statusComplete)
        FM_LensLink_endStatus(false, 0, 0, false, 0);
}

static void acknowledge_preparation(uint32_t value, void *unused)
{
    (void)value;
    (void)unused;
    if ((link_state.active & FM_LENS_FINISH_PREPARATION) &&
        lens_compat_lens_state[LENS_LINK_XPP_LENS_PREPARATION_STATE_OFFSET] == 2)
        lens_compat_lens_state[LENS_LINK_XPP_LENS_PREPARATION_STATE_OFFSET] = 0;
}

void FM_LensLinkXpp_reply(unsigned int status, const uint8_t *reply)
{
    bool ok = !status && reply;
    unsigned int code = ok ? reply[LENS_LINK_XPP_LENS_LINK_APERTURE_REPLY_CODE_OFFSET] : 0;
    bool valid = ok && !reply[LENS_LINK_XPP_LENS_LINK_APERTURE_REPLY_BUSY_OFFSET] &&
                 lens_aperture_code_class(code) == 0;
    FM_ReportedAperture accepted = {0};
    unsigned int token = FM_LensLinkProvider_enter();
    if (valid && link_state.pending && link_state.pending_current &&
        (link_state.active & FM_LENS_STATUS_REPLY) && link_state.sample_sequence != UINT32_MAX) {
        accepted.mount = link_state.mount;
        accepted.sequence = link_state.sample_sequence + 1;
    }
    FM_LensLinkProvider_leave(token);
    FM_LensLink_endStatus(ok, reply, reply ? 4 : 0, valid, code);
    /* The visitor revalidates the exact published sample after policy
     * callbacks. Reset/replacement cannot acknowledge the new lens. */
    if (accepted.sequence)
        (void)FM_LensLink_visitSample(accepted, acknowledge_preparation, 0);
}

bool FM_LensLinkXpp_complete(unsigned int native_result, unsigned int operation)
{
    unsigned int token = FM_LensLinkProvider_enter();
    bool complete = !native_result && (link_state.active & FM_LENS_FINISH_PREPARATION);
    if (complete)
        lens_compat_lens_state[LENS_LINK_XPP_LENS_PREPARATION_STATE_OFFSET] = operation ? 1 : 2;
    FM_LensLinkProvider_leave(token);
    return complete;
}
