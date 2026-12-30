"""X-S10 3.11: the TONE EFFECTS rows on the Focal menu's I.Q. tab, every value through the keypad.

lib/menu/xpp places tone-effects/xpp's seven value rows (VIGNETTE, HIGHLIGHT ROLLOFF and SPLIT TONING's SHADOWS,
SHADOW HUE, HIGHLIGHTS, HIGHLIGHT HUE and BALANCE) on the I.Q. list, as on the X-T20 2.11; the X-S10 has the stock
MONOCHROMATIC COLOR (XPP_TONE_NATIVE_MONO), so the mod adds no WC / MG page. The Focal page lists them as I.Q. rows.
Each choice is applied with MENU/OK and checked in the stored setting (xpp/tone_effects.c TONE_ROW: the menu index
plus the row's first value, -2 for BALANCE); walk_picker applies each row's starting value last. It does not
shoot."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311 import focal_nav as nav

GRADE4 = ['OFF', 'WEAK', 'MEDIUM', 'STRONG']
GRADE3 = ['OFF', 'WEAK', 'STRONG']
HUES = ['RED', 'ORANGE', 'YELLOW', 'GREEN', 'CYAN', 'BLUE', 'PURPLE', 'MAGENTA']
BALANCE = ['-2', '-1', '0', '+1', '+2']
# (row, setting, captions in the row's order, stored value of the first caption): xpp/tone_effects.c TONE_ROW.
ROWS = (
    ('VIGNETTE', 'tone_vignette', GRADE4, 0),
    ('HIGHLIGHT ROLLOFF', 'tone_rolloff', GRADE3, 0),
    ('SHADOWS', 'tone_shadow', GRADE3, 0),
    ('SHADOW HUE', 'tone_shadow_hue', HUES, 0),
    ('HIGHLIGHTS', 'tone_highlight', GRADE3, 0),
    ('HIGHLIGHT HUE', 'tone_highlight_hue', HUES, 0),
    ('BALANCE', 'tone_balance', BALANCE, -2),
)


@walkthrough('Choose TONE EFFECTS on the X-S10', role='test')
def tone_rows(camera, guide):
    nav.open_page(camera)
    if nav.state(camera).tab:
        nav.rail_to(camera, 0)              # I.Q. is the first tab
    for row, setting, labels, first in ROWS:
        choices = nav.walk_picker(camera, guide, row, lambda setting=setting: nav.mod_int(camera, setting),
                                  lambda index, first=first: first + index)
        assert choices == labels, (row, choices)
    nav.close_page(camera)
    assert camera.focal_health().error == 0
