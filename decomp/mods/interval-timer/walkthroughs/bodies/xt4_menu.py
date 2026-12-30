"""X-T4 2.12: the interval timer rows of SHOOTING SETTING on the Focal page, with the X-S10 guides' steps and checks.

INTERVAL PRIORITY MODE (xs10/walkthroughs/priority.py): the row's place after INTERVAL TIMER SHOOTING EXPOSURE
SMOOTHING, the live value after each choice and the saved setting. No interval run is started.

INTERVAL TIMER SHOOTING EXPOSURE SMOOTHING (xs10/walkthroughs/smoothing.py) is stock (manual printed p. 143), so
interval-timer adds no row for it. Stock's setting reader takes UI_SETP_INTERVAL_STABILIZATION from +0x3de of settings
bank 0 (0x01118740..50)."""
from importlib import import_module

from emulator.viewer.xt4_212 import focal_nav as nav
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built

priority = import_module('decomp.mods.interval-timer.walkthroughs.bodies.xs10_priority')
smoothing = import_module('decomp.mods.interval-timer.walkthroughs.bodies.xs10_smoothing')

SETTINGS_BANK0, SMOOTHING_BYTE = 0x01aca4a4, 0x3de


@needs_built('focalized-ui')
@walkthrough('Choose INTERVAL PRIORITY MODE on the X-T4', role='test')
def priority_row(camera, guide):
    priority.choose_priority(camera, guide, nav)


@needs_built('focalized-ui')
@walkthrough('Turn INTERVAL TIMER SHOOTING EXPOSURE SMOOTHING on and off on the X-T4', role='test')
def smoothing_row(camera, guide):
    smoothing.choose_smoothing(camera, guide, nav, SETTINGS_BANK0 + SMOOTHING_BYTE)
