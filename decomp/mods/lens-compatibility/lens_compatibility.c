#include "fm_exposure_reported_aperture.h"
#include "fm_lens_link.h"
#include "fm_lens_profile.h"

/* The profile matcher uses one mask for link and exposure capabilities.
 * This private bit never reaches a lens-link decision. */
#define METER_FROM_REPORTED_APERTURE (UINT32_C(1) << 31)

static const uint8_t nokton_identity[] = {
    'C', 'O', '2', '0', '1', 'A', 0, 0,
    'C', 'L', 'S', 'N', 'W', '0', '1', '1',
};
static const char *const nokton_firmware_ids[] = {"xe3-132"};
static const struct FM_LensProfileStartupEdit nokton_startup_edits[] = {
    {0x4f, 0x02}, {0x50, 0x70}, {0x51, 0x02},
    {0x52, 0x70}, {0x53, 0x02}, {0x54, 0x70},
};

static const struct FM_LensProfile profiles[] = {{
    .identity = nokton_identity,
    .identity_length = sizeof nokton_identity,
    .firmware_ids = nokton_firmware_ids,
    .firmware_count = sizeof nokton_firmware_ids / sizeof nokton_firmware_ids[0],
    .startup_edits = nokton_startup_edits,
    .startup_edit_count = sizeof nokton_startup_edits / sizeof nokton_startup_edits[0],
    .fixes = FM_LENS_STARTUP_PAGE | FM_LENS_STATUS_POLL | FM_LENS_STATUS_REPLY |
             FM_LENS_FINISH_PREPARATION | METER_FROM_REPORTED_APERTURE,
    .required_hooks = FM_LENS_IDENTIFY | FM_LENS_STARTUP_PAGE | FM_LENS_STATUS_POLL |
                      FM_LENS_STATUS_REPLY | FM_LENS_FINISH_PREPARATION |
                      METER_FROM_REPORTED_APERTURE,
}};

static const struct FM_LensProfile *matching_profile(const struct FM_LensLinkPolicy *event)
{
    uint32_t hooks = event->hooks & ~METER_FROM_REPORTED_APERTURE;
    if (FM_Exposure_canUseReportedAperture())
        hooks |= METER_FROM_REPORTED_APERTURE;
    return FM_LensProfile_match(profiles, sizeof profiles / sizeof profiles[0],
                                event->identity, event->identity_length,
                                event->firmware_id, hooks);
}

/* Lens-link supplies a mount-qualified snapshot on each occurrence and starts
 * status delivery after accepting startup. Exposure qualifies each sample and
 * withdrawal again at its own boundary. */
static void apply_profile(const struct FM_LensLinkPolicy *event)
{
    if (!event->mount.value)
        return;

    if (event->kind == FM_LENS_LINK_ENDED) {
        FM_Exposure_withdrawReportedAperture(event->mount);
        return;
    }

    const struct FM_LensProfile *profile = matching_profile(event);
    if (!profile)
        return;

    switch (event->kind) {
    case FM_LENS_LINK_IDENTIFIED:
        if (event->decision)
            event->decision->fixes = profile->fixes & ~METER_FROM_REPORTED_APERTURE;
        break;
    case FM_LENS_LINK_STARTUP:
        if (event->decision) {
            event->decision->page_accepted =
                FM_LensProfile_patchPage(profile, event->page, event->page_length);
            if (!event->decision->page_accepted)
                FM_Exposure_withdrawReportedAperture(event->mount);
        }
        break;
    case FM_LENS_LINK_STATUS:
        if ((profile->fixes & METER_FROM_REPORTED_APERTURE) && event->reply_ok &&
            event->aperture.sequence && event->aperture.mount.value == event->mount.value)
            (void)FM_Exposure_useReportedAperture(event->aperture);
        break;
    case FM_LENS_LINK_ENDED:
        break;
    }
}
FM_ON(FM_LensLinkPolicy, apply_profile);
