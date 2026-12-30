"""X-S10 3.11: FILM SIMULATION's list, still: the lines under a film's name stay on their own lines.

Stock condenses a line of a film's description that is wider than the card. The Focal card broke it in two and drew the
next line over the second half (Velvia, CLASSIC CHROME, PRO Neg. Std, CLASSIC Neg., ETERNA, ETERNA BLEACH BYPASS and
ACROS). The picture is the check: the rows of the card that hold text fall into one band per line, each no taller than
a line of text, one line pitch apart."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files

from emulator.viewer.xs10_311 import focal_nav as nav

menu = import_module('decomp.mods.focalized-ui.xs10.walkthroughs.menu')

TEXT_BOX = 217, 264, 507, 393           # under the name, and past the card's end
PITCH, TALLEST = 30, 24                 # rows of the 720 x 480 screen
INK = 3 * 90


def _lines(camera):
    """(first row, rows) of each band of text on the card."""
    left, top, right, bottom = TEXT_BOX
    pixels, width = camera.pixels(TEXT_BOX), right - left
    inked = [any(sum(pixel) < INK for pixel in pixels[at:at + width]) for at in range(0, len(pixels), width)]
    assert len(inked) == bottom - top
    starts = [row for row, ink in enumerate(inked) if ink and (row == 0 or not inked[row - 1])]
    return [(start, next((row for row in range(start, len(inked)) if not inked[row]), len(inked)) - start)
            for start in starts]


@card_files(menu.EVERY_FILM)
@walkthrough("A film's description keeps its lines apart on the X-S10", role='test')
def lines(camera, guide):
    camera.set_mode_dial('M')
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, menu.IMAGE_QUALITY))
    opened = nav.open_picker(camera, 'FILM SIMULATION')
    shown = {}
    for at in range(opened.choices):
        film = nav.state(camera).choice_key
        camera._run_for(300_000_000)
        with guide.step(f'Film {film:#x}'):
            shown[hex(film)] = _lines(camera)
        if at + 1 < opened.choices:
            before = nav.state(camera).choice
            camera.press('down', until=lambda before=before: nav.state(camera).choice != before,
                         description='the next film')
    assert len(shown) == opened.choices
    wrong = {film: bands for film, bands in shown.items()
             if not bands or any(rows > TALLEST for _, rows in bands)
             or any(abs(b[0] - a[0] - PITCH) > 3 for a, b in zip(bands, bands[1:]))}
    assert not wrong, wrong
    assert camera.focal_health().error == 0
