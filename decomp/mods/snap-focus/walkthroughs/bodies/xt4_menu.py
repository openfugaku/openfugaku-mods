"""X-T4 2.12: choose the MF SNAP FOCUS distance on the Focal page's IMAGE QUALITY SETTING tab.

The X-S10 guide's steps and checks (xs10/walkthroughs/menu.py): each distance, OFF, and DISP/BACK in the chooser."""
from importlib import import_module

from emulator.viewer.xt4_212 import focal_nav as nav
from fujimod.walkthroughs import walkthrough

shared = import_module('decomp.mods.snap-focus.walkthroughs.bodies.xs10_menu')


@walkthrough('Choose the MF SNAP FOCUS distance on the X-T4', role='test')
def distance_row(camera, guide):
    shared.choose_distances(camera, guide, nav)
