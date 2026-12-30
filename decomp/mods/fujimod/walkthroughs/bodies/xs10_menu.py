"""X-S10 3.11: SET UP > DEVTOOLS in the Focal menu: BUILD OVERLAY and OVERLAY RENDERING, every value through the keypad.

The X-S10 compiles the X-E4's Focal page, and its navigation is the X-E4's (`emulator.viewer.xs10_311.focal_nav`), so
the X-E4 guide's steps and checks run here; only the rear screen differs (720x480), and the guides this body reports
are its own."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough

shared = import_module('decomp.mods.fujimod.walkthroughs.bodies.xe4_menu')

# The X-S10 rear screen (rows, columns of a captured frame).
SCREEN = (480, 720)


@walkthrough('Choose BUILD OVERLAY on the X-S10', role='test')
def build_overlay(camera, guide):
    shared.walk_build_overlay(camera, guide, SCREEN)


@walkthrough('Choose OVERLAY RENDERING on the X-S10', role='test')
def overlay_rendering(camera, guide):
    shared.overlay_rendering(camera, guide)
