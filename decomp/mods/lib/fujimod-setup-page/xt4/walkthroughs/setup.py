"""X-T4 2.12: SET UP > FUJIMOD SET-UP, the shared guides that apply to this body, under their shared names.

The page is part of the menu's X100VI look, so the SD card names no MENU STYLE; the steps and checks are the shared
guide's (../../walkthroughs/setup.py). OTA update is listed so that a build without the mod reports why."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import tree_nav as nav
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.fixtures import card_files

shared = import_module('decomp.mods.lib.fujimod-setup-page.walkthroughs.setup')


@card_files(nav.DEFAULT_LOOK)
@walkthrough('List the build’s mods', feature='fujimod_setup')
def mods(camera, guide):
    shared.mods(camera, guide)


@needs_built('ota-update')
@walkthrough('Join the OTA network and download the next FujiMod release', feature='fujimod_setup')
def wifi_updates(camera, guide):
    shared.wifi_updates(camera, guide)
