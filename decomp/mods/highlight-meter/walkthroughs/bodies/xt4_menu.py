"""X-T4 2.12: highlight-meter on the Focal page. SHOOTING SETTING > PHOTOMETRY offers HIGHLIGHT (key 5) after the
stock choices, and I.Q. > HIGHLIGHT METERING chooses where HIGHLIGHT places the brightest region (LOW or HIGH).

MENU/OK opens the Focal page with Focalized UI linked. PHOTOMETRY is a stock row: lib/menu-stock-choices/photometry
adds HIGHLIGHT to its choices (RAW HIGHLIGHT, key 6, is raw-exposure's and is offered only while IMAGE QUALITY records
RAW; its guide covers it). Every
PHOTOMETRY choice is applied and read back as the stock value the page applied with the latch, and the row ends on
the value it started on. Choosing HIGHLIGHT sets the stock photometry to MULTI (key 0) and the binding's file-local latch
`highlight_enabled` to 1 (highlight-meter/xpp/selection.c); a stock choice clears the latch. HIGHLIGHT METERING is an XPP_MENU_ENTRY (highlight-meter/xpp/xp4_level.c); each choice is read back in
the mod's `highlight_gr_level` (LOW 0, HIGH 1)."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt4_212 import focal_nav as nav

PHOTOMETRY = 'PHOTOMETRY'
LABELS = ['MULTI', 'CENTER WEIGHTED', 'SPOT', 'AVERAGE', 'HIGHLIGHT']
# (stock photometry value, highlight_enabled) after each choice.
APPLIED = {'MULTI': (0, 0), 'CENTER WEIGHTED': (1, 0), 'SPOT': (2, 0), 'AVERAGE': (3, 0), 'HIGHLIGHT': (0, 1)}
LEVEL_ROW = 'HIGHLIGHT METERING'
LEVELS = {'LOW': 0, 'HIGH': 1}        # HIGHLIGHT_GR_LEVEL_LOW, HIGHLIGHT_GR_LEVEL_HIGH (meter.h)


@walkthrough('Choose HIGHLIGHT metering on the X-T4', role='test')
def highlight_row(camera, guide):
    status = camera.mod_value('highlight_xpp_status')
    assert status < 0x80000000, hex(status)  # highlight_choice_register() failed (negative)
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'SHOOTING SETTING'))
    labels = nav.walk_picker(camera, guide, PHOTOMETRY,
                             lambda: (nav.state(camera).value, nav.local_int(camera, 'highlight_enabled')), APPLIED)
    assert labels == LABELS, labels
    nav.close_page(camera)
    assert camera.focal_health().error == 0


@walkthrough('Choose HIGHLIGHT METERING LOW and HIGH on the X-T4', role='test')
def highlight_level(camera, guide):
    nav.open_page(camera)
    if nav.state(camera).tab:
        nav.rail_to(camera, 0)              # I.Q. is the first tab
    labels = nav.walk_picker(camera, guide, LEVEL_ROW, lambda: camera.mod_value('highlight_gr_level'), LEVELS)
    assert labels == list(LEVELS), labels
    nav.close_page(camera)
    assert camera.focal_health().error == 0
