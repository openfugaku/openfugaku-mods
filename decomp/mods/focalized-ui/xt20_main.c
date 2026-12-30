#include "fm_focal_host.h"
#include "focal_ui.h"
#include "focal_assets.h"
#include "focal_gesture.h"
#include "input_profile.h"
#include "touch_params.h"
#include "xpp_settings.h"

extern const struct FM_FocalRoot *FM_XppFocal_root(void);
extern void FM_XppFocal_prepare(void);
extern int FM_XppFocal_hidden(void);
extern int FM_XppFocal_retry(unsigned int key, unsigned int phase);
extern void FM_XppFocal_registration(int registered, unsigned int language_id);
extern const struct Focal_Artwork Focalized_artwork;

static unsigned int xt20_clock_counts(unsigned int periods_ahead)
{
    return FM_FocalClock_fromMs(FM_FocalHost_timestampMs(), periods_ahead, 33u);
}

static const struct FM_FocalClock xt20_clock = {
    .counts = xt20_clock_counts,
};

static struct FM_FocalPage xt20_pages;

static void xt20_start(void)
{
    int result;
    extern void Focalized_xt20FlightRecord(unsigned int event, unsigned int page);
    Focalized_xt20FlightRecord(0, 0); /* BOOT: written with the first later entry */
    FM_XppFocal_prepare();
    /* The host is shared: another mod's page or live-view overlay can attach
     * beside this one. */
    xt20_pages = (struct FM_FocalPage){
        .root = FM_XppFocal_root(),
        .artwork = &Focalized_artwork,
        .touch = &Focalized_touchParams,
        .clock = &xt20_clock,
        .key_pressed = Focalized_inputIsPress,
        .key_released = Focalized_inputIsRelease,
        .covered = FM_XppFocal_hidden,
        .retry = FM_XppFocal_retry,
    };
    result = FM_FocalHost_attachPage(&xt20_pages);
    FM_XppFocal_registration(result == 0, FM_FocalHost_language());
}

XPP_LATE_START(xt20_start);
