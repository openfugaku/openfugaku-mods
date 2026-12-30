"""X-S10 3.11: I.Q. > FILM EFFECTS > LIGHT LEAKS > LEAKS, COLOR and EXPIRED in the Focal menu, every value through the
keypad.

lib/film-effects puts FILM EFFECTS on the I.Q. list after the X-S10's TONE CURVE row (XPP_SHADOW_TONE_ROW 0x2f), as a
page with LIGHT LEAKS's own page in it. The X-S10 compiles the X-T3's Focal page and the same light-leaks rows, so
the X-T3 guide's steps and checks run here unchanged through the shared published-state navigation: each choice is
applied with MENU/OK and checked in the mod's own state, the starting value last."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough

shared = import_module('decomp.mods.light-leaks.walkthroughs.page-tables.menu')


@walkthrough('Choose LIGHT LEAKS on the X-S10', role='test')
def light_leaks_rows(camera, guide):
    shared.light_leaks(camera, guide)
