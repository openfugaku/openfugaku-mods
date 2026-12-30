#include <assert.h>
#include <string.h>
#include "fm_lens_link_provider.h"

static struct FM_LensLinkState state;
static bool locked;
static uint32_t hooks = FM_LENS_IDENTIFY | FM_LENS_STARTUP_PAGE | FM_LENS_STATUS_POLL |
                        FM_LENS_STATUS_REPLY | FM_LENS_FINISH_PREPARATION;

struct FM_LensLinkState *FM_LensLinkProvider_state(void) { return &state; }
unsigned int FM_LensLinkProvider_enter(void)
{
    assert(!locked);
    locked = true;
    return 37;
}
void FM_LensLinkProvider_leave(unsigned int token)
{
    assert(locked && token == 37);
    locked = false;
}
uint32_t FM_LensLinkProvider_hooks(void) { return hooks; }
const char *FM_LensLinkProvider_firmwareId(void) { return "test-body"; }

#if FM_TEST_CLIENTS == 0
const FM_Subscriber empty_range[1] __asm__("fm_test_empty_range") = {{0}};
#else
static unsigned int deliveries, statuses;
static uint32_t desired;
static FM_ReportedAperture last_report;
static bool invalidate_page;

static void copy_value(uint32_t value, void *out)
{
    assert(locked);
    *(uint32_t *)out = value;
}

static void policy(const struct FM_LensLinkPolicy *e)
{
    assert(!locked);
    assert(e->identity && e->identity_length && e->firmware_id);
    assert(!strcmp(e->firmware_id, "test-body"));
    assert(e->hooks == hooks);
    ++deliveries;
    switch (e->kind) {
    case FM_LENS_LINK_IDENTIFIED:
        if (e->identity_length == 2 && e->identity[0] == 'A' && !e->identity[1])
            e->decision->fixes = desired;
        break;
    case FM_LENS_LINK_STARTUP:
        assert(e->identity[0] == 'A');
        if (e->page_length >= 2) {
            e->page[1] = 42;
            e->decision->page_accepted = true;
        }
        if (invalidate_page) {
            FM_LensLink_reset();
            assert(e->identity[0] == 'A'); /* snapshot outlives current state */
        }
        break;
    case FM_LENS_LINK_STATUS:
        ++statuses;
        if (e->aperture.sequence) {
            uint32_t latest = UINT32_MAX, exact = 0;
            assert(FM_LensLink_visitLatest(e->mount, copy_value, &latest));
            assert(FM_LensLink_visitSample(e->aperture, copy_value, &exact) && latest == exact);
            last_report = e->aperture;
        }
        break;
    case FM_LENS_LINK_ENDED:
        assert(!FM_LensLink_mountCurrent(e->mount));
        break;
    }
}
FM_ON(FM_LensLinkPolicy, policy);
#if FM_TEST_CLIENTS == 2
static void other(const struct FM_LensLinkPolicy *e) { (void)e; assert(0); }
FM_ON(FM_LensLinkPolicy, other);
#endif
#endif

#if FM_TEST_CLIENTS == 1
static const uint8_t a[] = {'A', 0}, b[] = {'B', 0}, reply[] = {0, 0, 0, 0};

static void expect_value(FM_ReportedAperture sample, uint32_t expected)
{
    uint32_t value = UINT32_MAX;
    assert(FM_LensLink_visitSample(sample, copy_value, &value) && value == expected);
}

static void expect_stale(FM_ReportedAperture sample)
{
    uint32_t value = UINT32_MAX;
    assert(!FM_LensLink_visitSample(sample, copy_value, &value) && value == UINT32_MAX);
}

static void test_status(void)
{
    desired = FM_LENS_STARTUP_PAGE | FM_LENS_STATUS_POLL | FM_LENS_STATUS_REPLY |
              FM_LENS_FINISH_PREPARATION;
    FM_LensLink_identified(a, sizeof(a));
    FM_LensMount mount;
    uint8_t read[2] = {5,5};
    size_t size;
    assert(!FM_LensLink_readIdentity(&mount, read, 1, &size));
    assert(size == 2 && read[0] == 5 && !mount.value);
    assert(FM_LensLink_readIdentity(&mount, read, 2, &size) && !memcmp(read,a,2));
    assert(!FM_LensLink_shouldPoll() && !FM_LensLink_shouldCompletePreparation());
    uint8_t page[] = {17, 21, 9};
    assert(FM_LensLink_startupPage(page, sizeof(page)));
    assert(page[0] == 17 && page[1] == 42 && page[2] == 9);
    assert(FM_LensLink_shouldPoll() && FM_LensLink_shouldCompletePreparation());
    assert(FM_LensLink_beginStatus() && !FM_LensLink_shouldPoll());
    assert(!FM_LensLink_beginStatus());
    FM_LensLink_endStatus(true, reply, sizeof(reply), true, 5);
    expect_value(last_report, 5);
    FM_ReportedAperture first = last_report;
    assert(FM_LensLink_beginStatus());
    FM_LensLink_endStatus(true, reply, sizeof(reply), true, 0);
    expect_value(last_report, 0);
    expect_stale(first);
    /* A failed reply keeps the private observation; an unsolicited one is ignored. */
    assert(FM_LensLink_beginStatus());
    FM_LensLink_endStatus(false, reply, sizeof(reply), true, 9);
    unsigned int before = statuses;
    FM_LensLink_endStatus(true, reply, sizeof(reply), true, 9);
    assert(statuses == before);
    expect_value(last_report, 0);

    assert(FM_LensLink_beginStatus());
    assert(FM_LensLink_startupPage(page, sizeof(page)));
    expect_stale(last_report);
    assert(!FM_LensLink_beginStatus());
    FM_LensLink_endStatus(true, reply, sizeof(reply), true, 7);
    assert(statuses == before);
    assert(FM_LensLink_beginStatus());
    FM_LensLink_endStatus(true, reply, sizeof(reply), true, 9);
    expect_value(last_report, 9);
    FM_ReportedAperture prior_mount = last_report;
    assert(FM_LensLink_beginStatus());
    FM_LensLink_reset();
    assert(!FM_LensLink_mountCurrent(mount));
    uint32_t latest = UINT32_MAX;
    assert(!FM_LensLink_visitLatest(mount, copy_value, &latest) && latest == UINT32_MAX);
    FM_LensLink_identified(a, sizeof(a)); /* identical bytes, fresh mount */
    assert(FM_LensLink_startupPage(page, sizeof(page)));
    assert(!FM_LensLink_beginStatus());
    before = statuses;
    FM_LensLink_endStatus(true, reply, sizeof(reply), true, 17);
    assert(statuses == before);
    expect_stale(prior_mount);
    assert(FM_LensLink_beginStatus());
    FM_LensLink_endStatus(true, reply, sizeof(reply), true, 8);
    expect_value(last_report, 8);
    assert(last_report.mount.value != prior_mount.mount.value);
    FM_LensLink_identified(b, sizeof(b));
    expect_stale(last_report);
    assert(!FM_LensLink_shouldPoll() && !FM_LensLink_shouldCompletePreparation());
}

static void test_activation(void)
{
    uint8_t page[2] = {7, 9};
    desired = FM_LENS_FINISH_PREPARATION;
    FM_LensLink_identified(a, sizeof(a));
    assert(FM_LensLink_shouldCompletePreparation() && !FM_LensLink_shouldPoll());
    assert(!FM_LensLink_startupPage(page, sizeof(page)));
    assert(FM_LensLink_shouldCompletePreparation() && page[1] == 9);
    desired = FM_LENS_STATUS_POLL;
    FM_LensLink_identified(a, sizeof(a));
    assert(FM_LensLink_shouldPoll() && !FM_LensLink_shouldCompletePreparation());
    desired |= FM_LENS_STARTUP_PAGE;
    FM_LensLink_identified(a, sizeof(a));
    assert(!FM_LensLink_startupPage(page, 1) && page[1] == 9);
    assert(!FM_LensLink_shouldPoll());
    assert(!FM_LensLink_startupPage(page, sizeof(page))); /* declined for this mount */
    FM_LensLink_identified(a, sizeof(a));
    invalidate_page = true;
    assert(!FM_LensLink_startupPage(page, sizeof(page)));
    invalidate_page = false;
    assert(!FM_LensLink_shouldPoll());
    hooks &= ~FM_LENS_STARTUP_PAGE;
    FM_LensLink_identified(a, sizeof(a));
    assert(!FM_LensLink_shouldPoll());
}
#endif

int main(void)
{
#if FM_TEST_CLIENTS == 1
    assert(FM_LensLink_hooks() == hooks);
    test_status();
    test_activation();
#else
    uint8_t page[] = {1,2};
    FM_LensLink_identified(page, sizeof(page));
    assert(FM_LensLink_hooks() == 0);
    assert(!FM_LensLink_startupPage(page, sizeof(page)) && page[1] == 2);
    assert(!FM_LensLink_shouldPoll() && !FM_LensLink_shouldCompletePreparation());
#if FM_TEST_CLIENTS == 2
    assert(!deliveries);
#endif
#endif
    return 0;
}
