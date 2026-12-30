"""X-S10 3.11: I.Q. > FILM EFFECTS > FILM BORDERS > BORDERS and STYLE, and FILM EFFECTS > NEGATIVE, in the Focal menu,
every value through the keypad.

lib/film-effects puts FILM EFFECTS on the I.Q. list after the X-S10's TONE CURVE row (XPP_SHADOW_TONE_ROW 0x2f), as a
page with FILM BORDERS's own page and the NEGATIVE row in it. The X-S10 compiles the X-T3's Focal page and the same
film-borders rows, so the X-T3 guide's steps and checks run here unchanged through the shared published-state
navigation: each choice is applied with MENU/OK and checked in the mod's own state, the starting value last."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough

shared = import_module('decomp.mods.film-borders.walkthroughs.page-tables.menu')


@walkthrough('Choose FILM BORDERS on the X-S10', role='test')
def film_borders_rows(camera, guide):
    shared.film_borders(camera, guide)
