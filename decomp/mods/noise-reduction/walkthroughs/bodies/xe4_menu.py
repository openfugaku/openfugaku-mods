"""X-E4 2.01: IMAGE QUALITY SETTING > HIGH ISO NR in the Focal menu (the X-T3's NOISE REDUCTION row). The picker lists the stock -4..+4 values and
the mod's LUMA NR OFF and COLOR NR LOW (keys 10 and 11); each is applied through the keypad and read back from the
mod's own state (nr_xp4_enabled, nr_xp4_value).

The X-T3's second guide (the same extras on a CUSTOM SETTING slot page) has no X-E4 counterpart. The X-T3's slot
page is a stock table of settings, NOISE REDUCTION among them (C_SAVE_PARAM_NR_TBL). The X-E4's EDIT/SAVE CUSTOM
SETTING slots open UI_SETP_CUSTOM_MENU instead: SAVE CURRENT SETTINGS, EDIT/CHECK CURRENT SETTINGS, COPY, RESET and
EDIT CUSTOM NAME, and EDIT/CHECK is a row with no table of its own. No X-E4 table carries HIGH ISO NR for a slot
(lib/menu-stock-choices/noise-xt3/xp4/noise.c), as on the X-T4, which selects no such guide. A slot keeps the
extra through lib/custom-setting-extras, not through a menu row."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xe4_201 import focal_nav as nav

STOCK_CHOICES = 9
EXTRAS = ('LUMA NR OFF', 'COLOR NR LOW')
ROW = 'HIGH ISO NR'


def _extra(camera):
    """0 while a stock value is current, else the mod's extra key (10 LUMA NR OFF, 11 COLOR NR LOW)."""
    return nav.mod_int(camera, 'nr_xp4_value') if nav.mod_int(camera, 'nr_xp4_enabled') else 0


@walkthrough('Choose HIGH ISO NR on the X-E4', role='test')
def noise_reduction_row(camera, guide):
    nav.open_page(camera)
    choices = nav.walk_picker(camera, guide, ROW, lambda: _extra(camera),
                              lambda index: index + 1 if index >= STOCK_CHOICES else 0)
    assert len(choices) == STOCK_CHOICES + 2 and tuple(choices[STOCK_CHOICES:]) == EXTRAS, choices
    nav.close_page(camera)
    assert camera.focal_health().error == 0

