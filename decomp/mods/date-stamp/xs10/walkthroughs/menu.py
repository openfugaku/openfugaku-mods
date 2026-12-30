"""X-S10 3.11: I.Q. > FILM EFFECTS > DATE STAMP > STAMP, STYLE, FORMAT and CORNER in the Focal menu, every value
through the keypad.

lib/film-effects puts FILM EFFECTS on the I.Q. list after the X-S10's TONE CURVE row (XPP_SHADOW_TONE_ROW 0x2f, the
place of the X-T3's SHADOW TONE row), as a page with DATE STAMP's own page in it. The X-S10 compiles the X-T3's Focal
page and the same date-stamp/xp4 rows, so the X-T3 guide's steps and checks run here unchanged through the shared
published-state navigation: each choice is applied with MENU/OK and checked in the mod's own state, the starting value
last."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough

shared = import_module('decomp.mods.date-stamp.xt3.walkthroughs.menu')


@walkthrough('Choose DATE STAMP on the X-S10', role='test')
def date_stamp_rows(camera, guide):
    shared.date_stamp(camera, guide)
