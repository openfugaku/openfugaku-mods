#include <assert.h>
#include <string.h>
#include "fm_lens_link_provider.h"
#include "fm_critical_sections.h"

void FM_LensLinkXpp_capture(void);
void FM_LensLinkXpp_reset(void);
void FM_LensLinkXpp_startupComplete(void);
void FM_LensLinkXpp_startupSubmitResult(unsigned int, const void *);
const uint8_t *FM_LensLinkXpp_startup(const uint8_t *);
uint64_t FM_LensLinkXpp_submit(const uint8_t *, void *);
void FM_LensLinkXpp_submitResult(unsigned int, const void *);
void FM_LensLinkXpp_reply(unsigned int, const uint8_t *);
bool FM_LensLinkXpp_complete(unsigned int, unsigned int);

volatile uint8_t lens_compat_link_state[0x400];
volatile uint8_t lens_compat_lens_state[0x100];
unsigned int lens_compat_reply_site(unsigned int status, const uint8_t *reply)
{ (void)reply; return status + 10; }
unsigned int FM_LensLinkXpp_statusComplete(unsigned int, const uint8_t *);
unsigned int lens_link_startup_complete_site(unsigned int status, const void *reply)
{ (void)reply; return status + 10; }
unsigned int FM_LensLinkXpp_startupBorrowedComplete(unsigned int, const void *);
void *FM_LensLinkXpp_startupCallback(const uint8_t *, void *);
static bool locked, fail_enqueue;
static unsigned int submissions, statuses;
static void *last_callback;
static uint32_t fixes;
static FM_ReportedAperture last;

FM_CriticalToken FM_Critical_lock(FM_CriticalLock *lock)
{
    (void)lock;
    assert(!locked);
    locked = true;
    return 71;
}
void FM_Critical_unlock(FM_CriticalLock *lock, FM_CriticalToken token)
{
    (void)lock;
    assert(locked && token == 71);
    locked = false;
}
unsigned int lens_aperture_code_class(unsigned int code)
{
    assert(!locked);
    return code >= 31;
}
unsigned int lens_link_submit_status(const uint8_t *args, void *callback)
{
    assert(args && !locked);
    ++submissions;
    last_callback = callback;
    if (fail_enqueue)
        FM_LensLinkXpp_submitResult(1, callback);
    return 17;
}

static void policy(const struct FM_LensLinkPolicy *event)
{
    assert(!locked);
    if (event->kind == FM_LENS_LINK_IDENTIFIED)
        event->decision->fixes = fixes;
    if (event->kind == FM_LENS_LINK_STARTUP && event->page_length == 128) {
        event->page[0] = 42;
        event->decision->page_accepted = true;
    }
    if (event->kind == FM_LENS_LINK_STATUS) {
        ++statuses;
        if (event->aperture.sequence)
            last = event->aperture;
    }
}
FM_ON(FM_LensLinkPolicy, policy);

static void identity(uint8_t *page)
{
    lens_compat_link_state[0x10] = 0x14;
    uintptr_t address = (uintptr_t)page;
    for (unsigned int i = 0; i < sizeof address; ++i)
        lens_compat_link_state[0x18 + i] = (uint8_t)(address >> (8 * i));
    FM_LensLinkXpp_capture();
}
static void copy_code(uint32_t code, void *out) { *(uint32_t *)out = code; }

int main(void)
{
    uint8_t a[128] = {1}, b[128] = {2}, startup[128] = {7};
    const uint8_t args[] = {0,0,1}, reply[] = {0,0,0,7};
    fixes = FM_LENS_STARTUP_PAGE | FM_LENS_STATUS_POLL | FM_LENS_STATUS_REPLY |
            FM_LENS_FINISH_PREPARATION;
    identity(a);
    FM_LensMount mount;
    uint8_t bytes[16];
    size_t size;
    assert(FM_LensLink_readIdentity(&mount, bytes, sizeof bytes, &size) && bytes[0] == 1);
    FM_LensMount first_mount = mount;
    identity(b); /* another kind-14 transfer is not a new identity */
    assert(FM_LensLink_readIdentity(&mount, bytes, sizeof bytes, &size) && bytes[0] == 1);
    const uint8_t *sent = FM_LensLinkXpp_startup(startup);
    assert(sent != startup && sent[0] == 42 && startup[0] == 7);
    uint8_t request[4 + sizeof(uintptr_t)] = {0};
    uintptr_t loaned = (uintptr_t)sent;
    for (unsigned int i = 0; i < sizeof loaned; ++i)
        request[4 + i] = (uint8_t)(loaned >> (8 * i));
    assert(FM_LensLinkXpp_startupCallback(request, (void *)lens_link_startup_complete_site) ==
           (void *)FM_LensLinkXpp_startupBorrowedComplete);
    assert(FM_LensLinkXpp_startupBorrowedComplete(0, 0) == 10);
    assert(FM_LensLinkXpp_complete(0, 0) && lens_compat_lens_state[0xa2] == 2);
    assert(!FM_LensLinkXpp_complete(1, 1) && lens_compat_lens_state[0xa2] == 2);
    assert(FM_LensLinkXpp_submit(args, (void *)lens_compat_reply_site));
    assert(!FM_LensLinkXpp_submit(args, (void *)lens_compat_reply_site) && submissions == 1);
    assert(last_callback == (void *)FM_LensLinkXpp_statusComplete);
    assert(FM_LensLinkXpp_statusComplete(0, reply) == 10);
    assert(lens_compat_lens_state[0xa2] == 0 && statuses == 1);
    uint32_t code = 99;
    assert(FM_LensLink_visitSample(last, copy_code, &code) && code == 7);
    assert(FM_LensLinkXpp_submit(args, (void *)lens_compat_reply_site));
    FM_LensLinkXpp_reset(); /* contact removal */
    identity(b);
    assert(FM_LensLinkXpp_startup(startup) != startup);
    FM_LensLinkXpp_startupComplete();
    assert(!FM_LensLinkXpp_submit(args, (void *)lens_compat_reply_site));
    FM_LensLinkXpp_reply(0, reply); /* drains the old mount without publishing */
    assert(statuses == 1 && !FM_LensLink_visitSample(last, copy_code, &code));
    assert(FM_LensLink_readIdentity(&mount, bytes, sizeof bytes, &size) && bytes[0] == 2);
    assert(mount.value != first_mount.value);
    fail_enqueue = true;
    assert(FM_LensLinkXpp_submit(args, (void *)lens_compat_reply_site));
    fail_enqueue = false;
    assert(FM_LensLinkXpp_submit(args, (void *)lens_compat_reply_site));
    FM_LensLinkXpp_reply(0, reply);
    fixes = FM_LENS_STATUS_REPLY;
    FM_LensLinkXpp_reset();
    identity(a);
    lens_compat_lens_state[0xa2] = 2;
    assert(FM_LensLinkXpp_submit(args, (void *)lens_compat_reply_site));
    FM_LensLinkXpp_reply(0, reply);
    assert(lens_compat_lens_state[0xa2] == 2); /* no preparation capability requested */
    assert(!FM_LensLinkXpp_complete(0, 1));
    fixes = FM_LENS_STARTUP_PAGE;
    FM_LensLinkXpp_reset();
    identity(a);
    sent = FM_LensLinkXpp_startup(startup);
    assert(sent != startup);
    uint8_t overlapping[128] = {99};
    FM_LensLinkXpp_reset();
    identity(b);
    assert(FM_LensLinkXpp_startup(overlapping) == overlapping && sent[0] == 42);
    FM_LensLinkXpp_startupSubmitResult(1, (const void *)lens_link_startup_complete_site);
    assert(FM_LensLinkXpp_startup(overlapping) == overlapping && sent[0] == 42);
    FM_LensLinkXpp_startupComplete();
    FM_LensLinkXpp_reset();
    identity(b);
    assert(FM_LensLinkXpp_startup(startup) != startup);
    FM_LensLinkXpp_startupSubmitResult(1, (const void *)FM_LensLinkXpp_startupBorrowedComplete);
    assert(FM_LensLinkXpp_startup(startup) != startup);
    FM_LensLinkXpp_startupComplete();
    fixes = FM_LENS_STATUS_REPLY;
    FM_LensLinkXpp_reset();
    identity(a);
    assert(FM_LensLinkXpp_submit(args, (void *)lens_compat_reply_site));
    assert(last_callback == (void *)FM_LensLinkXpp_statusComplete);
    FM_LensLinkXpp_reset();
    fixes = 0;
    identity(b);
    assert(FM_LensLinkXpp_submit(args, (void *)lens_compat_reply_site));
    assert(last_callback == (void *)lens_compat_reply_site);
    unsigned int before = statuses;
    assert(lens_compat_reply_site(0, reply) == 10);
    FM_LensLinkXpp_submitResult(1, (const void *)lens_compat_reply_site);
    assert(statuses == before && FM_LensLinkProvider_state()->pending);
    assert(FM_LensLinkXpp_statusComplete(0, reply) == 10);
    assert(statuses == before && !FM_LensLinkProvider_state()->pending);
    lens_compat_link_state[0x10] = 0x0e;
    FM_LensLinkXpp_capture();
    assert(!FM_LensLink_mountCurrent(mount));
    return 0;
}
