"""X-T4 2.12: I.Q. > FILM EFFECTS > LIGHT LEAKS in the Focal menu, every value through the keypad.

The X-T4 compiles the X-T3's Focal page and the same rows, and its camera answers the X-T3's navigation, so the
X-T3 guide's steps and checks run here unchanged."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough

shared = import_module('decomp.mods.light-leaks.walkthroughs.page-tables.menu')


@walkthrough('Choose LIGHT LEAKS on the X-T4', role='test')
def light_leaks(camera, guide):
    shared.light_leaks(camera, guide)
