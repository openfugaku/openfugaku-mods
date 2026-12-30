"""X-S10 3.11: IMAGE QUALITY SETTING > FILM SIMULATION in the Focal menu: every film the film-sims mod adds to the
picker (choice keys from 0x20) is selected and applied through the keypad; the first film is restored.

On the X-S10 the added films are NOSTALGIC Neg., REALA ACE, Neutral and Positive Film (keys 0x20..0x23), after the stock films the
body has. The X-S10 compiles the X-T3's Focal page and the same I.Q. FILM SIMULATION row, so the X-T3 guide's steps
and checks run here unchanged through the shared published-state navigation. Its FILM ICONS guide does not apply:
lib/films/icon-choice has no X-S10 pack, and the X-S10's I.Q. FUJIMOD group has no FILM ICONS row."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough

shared = import_module('decomp.mods.film-sims.walkthroughs.focal-menu.menu')


@walkthrough('Choose the added films on the X-S10', role='test')
def added_films(camera, guide):
    shared.added_films(camera, guide)
