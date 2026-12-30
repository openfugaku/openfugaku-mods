"""X-S10 3.11: with the eye at the viewfinder, the Focal page is drawn in the viewfinder and follows the keys.

Stock presents its screens to the viewfinder (display 1, 1024x768) instead of the LCD (display 0, 720x480) while the
eye sensor sees an eye. The Focal page took MENU/OK and every key there, and its frame reached no pixmap: the target
named no viewfinder size, so the painters' hook (lib/menu/screen-overlays/xp4) passed those presents through and the
viewfinder kept the live view alone (this emulator, 2026-12-25: one frame published, none copied).

The guide reads the pixmap of stock's newest present of each display, the memory the LCD controller scans. A page in
the viewfinder must be the same page's LCD picture with each pixel taken from the LCD pixel under its top-left corner
(45 LCD columns on 64, 5 rows on 8), the stretch stock's own menus have there. The page opens in the viewfinder first
and is then read on the LCD, so a viewfinder that shows an older LCD page fails."""
import json
import struct

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311 import focal_nav as nav
from emulator.viewer.xt4_212.proximity_eye import set_eye, watch_every_entry

from . import _handoff as handoff

LCD, VIEWFINDER = 0, 1
SIZE = {LCD: (720, 480), VIEWFINDER: (1024, 768)}
SETTLED = 2.0           # longer than the page takes to draw an opening, a move or a switch of the display


class Presents:
    """Stock's presents of each display: the entries of osd_present_display (display, size, pixels, ...)."""

    def __init__(self, camera):
        self.camera, self.address = camera, camera.mod_address('osd_present_display')
        watch_every_entry(camera, [self.address])

    def newest(self, display, since):
        """(size, pixels address) of the newest present of `display` after the tick `since`."""
        rows = [row for row in json.loads(self.camera.board.native.pc_entries())
                if row['pc'] == self.address and row['tick'] > since and row['arguments'][0] == display]
        assert rows, f'stock presented nothing to display {display}'
        _, size, pixels = rows[-1]['arguments'][:3]
        return struct.unpack('<2H', self.camera.read(size, 4)), pixels

    def picture(self, display, since):
        size, pixels = self.newest(display, since)
        assert size == SIZE[display], (display, size)
        width, height = size
        return memoryview(self.camera.read(pixels, 4 * width * height)).cast('I')


def _stretched(lcd):
    """The LCD's 720x480 picture as the viewfinder shows it."""
    columns = [x * 45 // 64 for x in range(1024)]
    return [lcd[720 * (y * 5 // 8) + column] for y in range(768) for column in columns]


def _differing(a, b):
    return sum(x != y for x, y in zip(a, b, strict=True))


def _look(camera, presents, near):
    """Move the eye to the viewfinder or away and return the picture of the display that shows then."""
    since = camera.board.virtual_ticks
    set_eye(camera, near)
    handoff.run(camera, SETTLED)
    return presents.picture(VIEWFINDER if near else LCD, since)


@walkthrough(title='The Focal menu shows in the viewfinder on the X-S10', role='test')
def page(camera, guide):
    presents = Presents(camera)
    with guide.step('Look through the viewfinder'):
        live = _look(camera, presents, True)
    with guide.step('Press MENU/OK: the menu opens in the viewfinder'):
        since = camera.board.virtual_ticks
        nav.open_page(camera)
        handoff.run(camera, SETTLED)
        opened = presents.picture(VIEWFINDER, since)
        assert _differing(opened, live), 'the Focal page is open and the viewfinder shows the live view alone'
    with guide.step('Move down one row: the viewfinder follows'):
        since = camera.board.virtual_ticks
        nav.goto_index(camera, 1)
        handoff.run(camera, SETTLED)
        moved = presents.picture(VIEWFINDER, since)
        assert _differing(moved, opened), 'the viewfinder did not follow the key'
    with guide.step('Take the eye away: the LCD shows the same page'):
        lcd = _look(camera, presents, False)
        wrong = _differing(moved, _stretched(lcd))
        guide.report['viewfinder_pixels_unlike_the_lcd_page'] = wrong
        assert wrong == 0, f"{wrong} of the viewfinder's 786,432 pixels are not the LCD page's"
        assert _differing(lcd, [lcd[0]] * len(lcd)), 'the LCD page is empty'
    with guide.step('Close the menu'):
        nav.close_page(camera)
