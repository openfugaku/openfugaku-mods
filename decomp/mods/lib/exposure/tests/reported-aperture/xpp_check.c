#include <assert.h>
#include <string.h>
#include "fm_exposure_reported_aperture.h"
#include "fm_lens_link_provider.h"
#include "gen/exposure_xpp_target.generated.h"

extern int FM_ExposureXpp_apertureBound(void);
volatile uint8_t lens_compat_lens_state[5];
static struct FM_LensLinkState state;
static FM_ReportedAperture reported;
static bool locked, replace_during_encoding;
static unsigned int encode_calls;
static uint8_t iris[] = {0, 0, 0, 0};

struct FM_LensLinkState *FM_LensLinkProvider_state(void) { return &state; }
unsigned int FM_LensLinkProvider_enter(void) { assert(!locked); locked = true; return 3; }
void FM_LensLinkProvider_leave(unsigned int token) { assert(locked && token == 3); locked = false; }
uint32_t FM_LensLinkProvider_hooks(void) { return FM_LENS_IDENTIFY | FM_LENS_STATUS_REPLY; }
const char *FM_LensLinkProvider_firmwareId(void) { return "fake-body"; }

static void receive(const struct FM_LensLinkPolicy *event)
{
    assert(!locked);
    if (event->kind == FM_LENS_LINK_IDENTIFIED)
        event->decision->fixes = FM_LENS_STATUS_REPLY;
    if (event->kind == FM_LENS_LINK_STATUS && event->aperture.sequence)
        reported = event->aperture;
}
FM_ON(FM_LensLinkPolicy, receive);

static void status(unsigned int value)
{
    assert(FM_LensLink_beginStatus());
    iris[3] = (uint8_t)value;
    FM_LensLink_endStatus(true, iris, sizeof(iris), true, value);
}

unsigned int lens_encode_aperture_code(unsigned int code)
{
    assert(!locked);
    ++encode_calls;
    if (replace_during_encoding) {
        replace_during_encoding = false;
        status(17);
    }
    return code + 31;
}

int main(void)
{
    const uint8_t id[] = {0, 6};
    unsigned int cache = EXPOSURE_XPP_LENS_APERTURE_CACHE_OFFSET;
    unsigned int mode = EXPOSURE_XPP_LENS_APERTURE_ENCODING_MODE_OFFSET;
    assert(FM_Exposure_canUseReportedAperture());
    assert(FM_ExposureXpp_apertureBound() == -1);
    FM_LensLink_identified(id, sizeof(id));
    status(0);
    assert(FM_ExposureXpp_apertureBound() == -1);
    assert(FM_Exposure_useReportedAperture(reported));
    assert(lens_compat_lens_state[cache] == 31 && FM_ExposureXpp_apertureBound() == 0);
    lens_compat_lens_state[cache] = 255;
    assert(FM_ExposureXpp_apertureBound() == 0);

    FM_ReportedAperture first = reported;
    status(7);
    /* Latest metering applies during the next status delivery, before a
     * feature has had an opportunity to refresh its accepted handle. */
    assert(FM_ExposureXpp_apertureBound() == 7);
    unsigned int before = encode_calls;
    assert(!FM_Exposure_useReportedAperture(first) && encode_calls == before);
    lens_compat_lens_state[mode] = 1;
    assert(FM_Exposure_useReportedAperture(reported));
    assert(lens_compat_lens_state[cache] == 7);
    lens_compat_lens_state[cache] = 55;
    replace_during_encoding = true;
    assert(!FM_Exposure_useReportedAperture(reported));
    assert(lens_compat_lens_state[cache] == 55 && FM_ExposureXpp_apertureBound() == 17);
    FM_Exposure_withdrawReportedAperture(reported.mount);
    assert(FM_ExposureXpp_apertureBound() == -1);

    assert(FM_Exposure_useReportedAperture(reported));
    FM_LensLink_reset();
    assert(FM_ExposureXpp_apertureBound() == -1);
    assert(!FM_Exposure_useReportedAperture(reported));
    FM_LensLink_identified(id, sizeof(id));
    status(4);
    assert(FM_ExposureXpp_apertureBound() == -1);
    assert(FM_Exposure_useReportedAperture(reported));
    FM_Exposure_withdrawReportedAperture(first.mount);
    assert(FM_ExposureXpp_apertureBound() == 4);
    FM_Exposure_withdrawReportedAperture(reported.mount);
    assert(FM_ExposureXpp_apertureBound() == -1);
    return 0;
}
