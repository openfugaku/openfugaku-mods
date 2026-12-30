/* Byte-field XPP INPUT adapter. Bindings and instruction evidence: README.md. */
#include "fm_hook.h"
#include "../../include/fm_exposure_added_photometry.h"
#include "../../include/target/fm_added_photometry_xpp.h"

extern const volatile unsigned char input_record_mode[], input_photometry[];
extern const volatile unsigned char input_ccd_raw[], input_iso[], input_drange[];
extern const volatile unsigned char ui_mode[];
extern void input_apply_iso(unsigned int mode) __attribute__((long_call));
extern void input_apply_drange(unsigned int mode) __attribute__((long_call));
extern unsigned int iso_profile_current_row(unsigned int record_mode) __attribute__((long_call));
extern unsigned int input_iso_profile_index(unsigned int selection) __attribute__((long_call));
extern unsigned int input_auto_iso_base(unsigned int mode, unsigned int profile) __attribute__((long_call));

/* The body's native ISO enum (its INPUT eISO stringifier): the last Auto ceiling, and the fixed ISO range the
 * saved Auto profile's base can take. X-T20 2.11 defaults: Auto 0..6, base ISO200..12800 (11..29), ISO200 when the
 * getter falls back. A target overrides them through its located defines. */
#ifndef XPP_RAW_ISO_AUTO_LAST
#define XPP_RAW_ISO_AUTO_LAST 6u
#endif
#ifndef XPP_RAW_ISO_BASE_FIRST
#define XPP_RAW_ISO_BASE_FIRST 11u
#endif
#ifndef XPP_RAW_ISO_BASE_LAST
#define XPP_RAW_ISO_BASE_LAST 29u
#endif
#ifndef XPP_RAW_ISO_FALLBACK
#define XPP_RAW_ISO_FALLBACK 11u
#endif

void FM_Exposure_offerRawPhotometry(bool offered) { highlight_xpp_offer_raw(offered); }

int raw_highlight_xpp_quality(void)
{
    return input_ccd_raw[0] == 1 || input_ccd_raw[0] == 2;
}

static int active(void)
{
    return highlight_xpp_raw_selected() && raw_highlight_xpp_available();
}

void raw_highlight_xpp_changed(void)
{
    /* These routines resolve saved preferences through native availability;
     * only effective INPUT changes. No saved ISO/DR preference is replaced. */
    if (ui_mode[0] != 3) return;
    input_apply_drange(input_record_mode[0]);
    input_apply_iso(input_record_mode[0]);
    highlight_xpp_refresh();
}

int raw_highlight_xpp_iso(unsigned int *args)
{
    if (active() && args[0] <= XPP_RAW_ISO_AUTO_LAST) {
        unsigned int mode = input_record_mode[0];
        unsigned int profile = input_iso_profile_index(iso_profile_current_row(mode));
        unsigned int base = input_auto_iso_base(mode, profile);
        /* The native base table holds fixed ISO values (X-T20: ISO200..12800).
         * The getter's missing-profile fallback is ISO100: use the body's base ISO. */
        args[0] = base >= XPP_RAW_ISO_BASE_FIRST && base <= XPP_RAW_ISO_BASE_LAST ? base : XPP_RAW_ISO_FALLBACK;
    }
    return 0;
}
FM_ARM32_LONG_ENTRY_ARGS_WHEN_BYTE(input_set_iso, raw_highlight_xpp_iso, ui_mode, 3);

int raw_highlight_xpp_drange(unsigned int *args)
{
    if (active()) args[0] = 1; /* Native MODE_DRANGE_100, not X70 layout. */
    return 0;
}
FM_ARM32_LONG_ENTRY_ARGS_WHEN_BYTE(input_set_drange, raw_highlight_xpp_drange, ui_mode, 3);

void raw_highlight_xpp_set_quality_stock(void);
int raw_highlight_xpp_set_quality(unsigned int *args)
{
    int before = raw_highlight_xpp_available();
    FM_ENTRY_ARGS_STOCK(raw_highlight_xpp_set_quality, void (unsigned int))(args[0]);
    if (before != raw_highlight_xpp_available()) {
        if (highlight_xpp_raw_selected()) raw_highlight_xpp_changed();
        else highlight_xpp_refresh();
    }
    return 1;
}
FM_ARM32_LONG_ENTRY_ARGS_WHEN_BYTE(input_set_ccd_raw, raw_highlight_xpp_set_quality, ui_mode, 3);

/* X-T20 camera calibration 2026-11-18 (ISO 3200, f/1.7, one daylight scene): with
 * offset 0 the peak 1/48 x 1/32 green cell of the RAW HIGHLIGHT RAF sat 3.38 EV
 * below RAW clipping (brightest pixel 2.82 EV), so green clips about 305 cEV above
 * the still target. 280 keeps the brightest pixel of that scene just unclipped. */
#ifndef XPP_RAW_HIGHLIGHT_CLIP_OFFSET
#define XPP_RAW_HIGHLIGHT_CLIP_OFFSET 280
#endif
int FM_Exposure_rawClipOffset(void) { return XPP_RAW_HIGHLIGHT_CLIP_OFFSET; }
