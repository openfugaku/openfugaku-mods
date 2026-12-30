"""The release's Snap focus flow (tools/walkthroughs/release-heroes.json) on the X-S10: the fitted lens moves to the
saved distance from the button SNAP FOCUS is assigned to. The guide carries the shared flow's name (../hero.py)."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough

shared = import_module('decomp.mods.snap-focus.walkthroughs.bodies.xs10_button')


@shared.fitted_lens
@walkthrough('Snap to the saved distance with an assigned button', role='test', feature='snap_focus')
def snap_focus(camera, guide):
    shared.fn_snap_focus(camera, guide)
