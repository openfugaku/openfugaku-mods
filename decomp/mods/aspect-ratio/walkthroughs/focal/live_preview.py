"""The release's Aspect ratio flow (tools/walkthroughs/release-heroes.json) on an X-Processor 4 body whose Focal page
lists stock's menu: every ratio the row offers is chosen with the keys, held by the mod and shown by its row.

The guide carries the shared flow's name (../live_preview.py), which works on the EXR II bodies' menu."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.heroes import observe_options

shared = import_module('decomp.mods.aspect-ratio.walkthroughs.bodies.xt3_menu')
ITEM = 'aspect-ratio/shape_aspect_item'


@walkthrough('Every aspect ratio on the Focal page', role='test', feature='aspect_ratio')
def aspect_ratio(camera, guide):
    shared.choose_every_ratio(camera, guide, observe=lambda camera, guide: observe_options(camera, guide, ITEM))
