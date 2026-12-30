#include <assert.h>
#include <string.h>

#include "fm_exposure_reported_aperture.h"
#include "fm_lens_link.h"

enum {
    LINK_HOOKS = FM_LENS_IDENTIFY | FM_LENS_STARTUP_PAGE | FM_LENS_STATUS_POLL |
                 FM_LENS_STATUS_REPLY | FM_LENS_FINISH_PREPARATION,
    LINK_FIXES = FM_LENS_STARTUP_PAGE | FM_LENS_STATUS_POLL | FM_LENS_STATUS_REPLY |
                 FM_LENS_FINISH_PREPARATION,
};

static const uint8_t nokton[] = {
    'C', 'O', '2', '0', '1', 'A', 0, 0,
    'C', 'L', 'S', 'N', 'W', '0', '1', '1',
};
static bool exposure_supported = true;
static unsigned int exposure_updates, withdrawals;
static FM_ReportedAperture last_sample;
static FM_LensMount last_withdrawal;

bool FM_Exposure_canUseReportedAperture(void)
{
    return exposure_supported;
}

bool FM_Exposure_useReportedAperture(FM_ReportedAperture aperture)
{
    last_sample = aperture;
    ++exposure_updates;
    return true;
}

void FM_Exposure_withdrawReportedAperture(FM_LensMount mount)
{
    last_withdrawal = mount;
    ++withdrawals;
}

static struct FM_LensLinkPolicy request(enum FM_LensLinkEvent kind)
{
    return (struct FM_LensLinkPolicy) {
        .kind = kind,
        .mount = {4},
        .firmware_id = "xe3-132",
        .identity = nokton,
        .identity_length = sizeof nokton,
        .hooks = LINK_HOOKS,
    };
}

static void check_admission(void)
{
    struct FM_LensLinkDecision decision = {0};
    struct FM_LensLinkPolicy event = request(FM_LENS_LINK_IDENTIFIED);
    event.decision = &decision;
    FM_LensLinkPolicy_emit(&event);
    assert(decision.fixes == LINK_FIXES);
    assert(!decision.page_accepted && !exposure_updates && !withdrawals);

    decision.fixes = 0;
    exposure_supported = false;
    event.hooks |= UINT32_C(1) << 31;
    FM_LensLinkPolicy_emit(&event);
    assert(!decision.fixes);
    exposure_supported = true;
    event.hooks = LINK_HOOKS & ~FM_LENS_STATUS_REPLY;
    FM_LensLinkPolicy_emit(&event);
    assert(!decision.fixes);

    event.hooks = LINK_HOOKS;
    event.firmware_id = "xt20-211";
    FM_LensLinkPolicy_emit(&event);
    assert(!decision.fixes);

    event.firmware_id = "xe3-132";
    uint8_t other[sizeof nokton];
    memcpy(other, nokton, sizeof other);
    other[6] = 1;
    event.identity = other;
    FM_LensLinkPolicy_emit(&event);
    assert(!decision.fixes && !exposure_updates && !withdrawals);
}

static void check_startup(void)
{
    struct FM_LensLinkDecision decision = {0};
    struct FM_LensLinkPolicy event = request(FM_LENS_LINK_STARTUP);
    uint8_t page[128], original[sizeof page];
    memset(original, 0xbc, sizeof original);
    memcpy(page, original, sizeof page);
    event.decision = &decision;
    event.page = page;
    event.page_length = sizeof page;
    FM_LensLinkPolicy_emit(&event);
    assert(decision.page_accepted);
    assert(memcmp(page, original, 0x4f) == 0);
    const uint8_t edits[] = {2, 0x70, 2, 0x70, 2, 0x70};
    assert(memcmp(page + 0x4f, edits, sizeof edits) == 0);
    assert(memcmp(page + 0x55, original + 0x55, sizeof page - 0x55) == 0);
    assert(!exposure_updates && !withdrawals);

    memcpy(page, original, sizeof page);
    event.page_length = 0x54;
    FM_LensLinkPolicy_emit(&event);
    assert(!decision.page_accepted && !exposure_updates);
    assert(memcmp(page, original, sizeof page) == 0);
    assert(withdrawals == 1 && last_withdrawal.value == event.mount.value);
}

static void check_reported_aperture(void)
{
    struct FM_LensLinkPolicy event = request(FM_LENS_LINK_STATUS);
    event.aperture = (FM_ReportedAperture) {{4}, 19};
    FM_LensLinkPolicy_emit(&event);
    assert(!exposure_updates);

    event.reply_ok = true;
    event.aperture.sequence = 0;
    FM_LensLinkPolicy_emit(&event);
    assert(!exposure_updates);

    event.aperture = (FM_ReportedAperture) {{3}, 19};
    FM_LensLinkPolicy_emit(&event);
    assert(!exposure_updates);

    event.aperture.mount = event.mount;
    event.firmware_id = "test-100";
    FM_LensLinkPolicy_emit(&event);
    assert(!exposure_updates);

    event.firmware_id = "xe3-132";
    FM_LensLinkPolicy_emit(&event);
    assert(exposure_updates == 1);
    assert(last_sample.mount.value == event.mount.value && last_sample.sequence == 19);

    event = request(FM_LENS_LINK_ENDED);
    event.firmware_id = NULL;
    event.identity = NULL;
    FM_LensLinkPolicy_emit(&event);
    assert(exposure_updates == 1 && withdrawals == 2);
    assert(last_withdrawal.value == 4);
}

int main(void)
{
    check_admission();
    check_startup();
    check_reported_aperture();
    return 0;
}
