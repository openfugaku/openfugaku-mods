"""X-S10 3.11: IMAGE QUALITY SETTING > FILM EFFECTS > HALATION > STRENGTH, COLOR and SIZE in the Focal menu, every
value through the keypad.

lib/film-effects puts HALATION's page beside LIGHT LEAKS's on the FILM EFFECTS page. Each choice is applied with MENU/OK through the shared published-state navigation (`emulator.viewer.xs10_311.focal_nav`)
and read back from the mod's own setting (halation_strength, halation_color, halation_size: the choice index), the
starting value last. It does not shoot: the X-S10 still pass is not checked here."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311 import focal_nav as nav

IMAGE_QUALITY = 'IMAGE QUALITY SETTING'
PAGES = 'FILM EFFECTS', 'HALATION'
# x70_halation.h X70_HALO_* and the halation.c choices, in row order.
STRENGTHS = ['OFF', 'WEAK', 'MEDIUM', 'STRONG', 'ULTRA']
COLORS = ['WARM', 'NEUTRAL', 'RED']
SIZES = ['REALISTIC', 'MEDIUM', 'LARGE']


def _walk(camera, guide, row, setting, labels):
    nav.open_page(camera)
    tab = nav.tab_index(camera, IMAGE_QUALITY)
    if nav.state(camera).tab != tab:
        nav.rail_to(camera, tab)
    for page in PAGES:
        nav.enter_group(camera, page)
    choices = nav.walk_picker(camera, guide, row, lambda: nav.mod_int(camera, setting))
    assert choices == labels, (row, choices)
    for _ in PAGES:
        nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0


@walkthrough('Choose HALATION STRENGTH on the X-S10', role='test')
def strength_row(camera, guide):
    _walk(camera, guide, 'STRENGTH', 'halation_strength', STRENGTHS)


@walkthrough('Choose HALATION COLOR on the X-S10', role='test')
def color_row(camera, guide):
    _walk(camera, guide, 'COLOR', 'halation_color', COLORS)


@walkthrough('Choose HALATION SIZE on the X-S10', role='test')
def size_row(camera, guide):
    _walk(camera, guide, 'SIZE', 'halation_size', SIZES)
