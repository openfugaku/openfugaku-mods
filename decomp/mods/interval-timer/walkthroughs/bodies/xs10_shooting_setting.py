"""The X-S10 3.11 SHOOTING SETTING tab of the Focal page, for the interval timer guides."""
from emulator.viewer.xs10_311 import focal_nav as nav

SMOOTHING = 'INTERVAL TIMER SHOOTING EXPOSURE SMOOTHING'
PRIORITY = 'INTERVAL PRIORITY MODE'


def open_shooting_setting(camera, nav=nav):
    """`nav`: the body's Focal navigation; the X-T4's guides pass theirs."""
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'SHOOTING SETTING'))
