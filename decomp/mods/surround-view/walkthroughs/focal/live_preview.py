"""The release's Surround view flow (tools/walkthroughs/release-heroes.json) on an X-Processor 4 body whose Focal page
lists stock's menu: every SURROUND VIEW choice is made with the keys, held by the mod and shown by its row. The guide
carries the shared flow's name (../live_preview.py)."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough

shared = import_module('decomp.mods.surround-view.walkthroughs.bodies.xt3_menu')


@walkthrough('Every Surround View on the Focal page', role='test', feature='surround_view')
def surround_view(camera, guide):
    shared.choose_every_view(camera, guide)
