"""X-S10 3.11: INTERVAL TIMER SHOOTING EXPOSURE SMOOTHING is stock (tools/bringup/body_capabilities.json
stock_features interval_exposure_smoothing), so interval-timer adds no row
for it. The guide drives the stock row on the Focal page, which MENU/OK opens with Focalized UI linked.

SHOOTING SETTING > INTERVAL TIMER SHOOTING EXPOSURE SMOOTHING lists ON and OFF. Each choice is applied with MENU/OK and
read back as the byte stock's own list of the row stores for it: +0x3df of settings bank 0, 0 for ON and 1 for OFF
(measured on the stock menu, where DOWN from ON to OFF writes 0 -> 1)."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built

from .xs10_shooting_setting import SMOOTHING, open_shooting_setting, nav

SETTINGS_BANK0, SMOOTHING_BYTE = 0x01b60504, 0x3df
STORED = {'ON': 0, 'OFF': 1}


def choose_smoothing(camera, guide, nav, stored):
    """The guide's steps with a body's navigation and the address of its stored byte; the X-T4 runs them too."""
    open_shooting_setting(camera, nav)
    labels = nav.walk_picker(camera, guide, SMOOTHING, lambda: camera.read(stored, 1)[0], STORED)
    assert labels == list(STORED), labels
    nav.close_page(camera)
    assert camera.focal_health().error == 0


@needs_built('focalized-ui')
@walkthrough('Turn INTERVAL TIMER SHOOTING EXPOSURE SMOOTHING on and off on the X-S10', role='test')
def smoothing_row(camera, guide):
    choose_smoothing(camera, guide, nav, SETTINGS_BANK0 + SMOOTHING_BYTE)
