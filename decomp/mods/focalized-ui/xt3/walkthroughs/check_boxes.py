"""X-T3 5.11: the check boxes of the Focal menu are the ones stock's own pages show.

A check box row is a stock setting of two rows without captions, keys 0 and 1. Stock draws the box checked when the
setting holds key 0.

`STOCK_PAGES` is the reference: stock's own pages on a stock boot (strict emulator runs, 2026-12-22, no mods), with
the settings the guide boots with.

- SET UP > SCREEN SET-UP > DISP. CUSTOM SETTING: of its first eight rows FOCUS FRAME, MF DISTANCE INDICATOR and
  SHOOTING MODE were checked and the other five were not; stock's getter held key 0 for the three checked rows and
  key 1 for the others. MENU/OK on FRAMING GUIDELINE then checked its box, changed bank 0 byte 0x31e from 1 to 0, and
  stock's shooting screen drew the framing grid.
- SET UP > SCREEN SET-UP > LARGE INDICATORS DISP. SETTING > Expo. DISP.: S-SPEED, APERTURE and ISO were checked and
  Expo. Comp.(Digit) was not (bank 0 bytes 0x355 to 0x358: 0, 0, 1, 0), and the page's preview of the large
  indicators showed the shutter speed, the aperture and the ISO value and no exposure compensation digits. MENU/OK on
  S-SPEED unchecked it and changed 0x355 from 0 to 1; MENU/OK on Expo. Comp.(Digit) checked it and changed 0x357
  from 1 to 0.
- SET UP > BUTTON/DIAL SETTING > LOCK > FUNCTION SELECTION: none of its first eight rows was checked (bank 0 bytes
  0x1f3 and 0x1f4, FOCUS MODE and APERTURE, held 1). MENU/OK on FOCUS MODE checked it and changed 0x1f3 from 1 to 0.

The guide changes no setting and compares the rows a page lists without scrolling. Before the fix the three pages
published the other box for every row, with the artwork ids of another firmware, which are no check boxes here.
"""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import focal_nav as nav

SET_UP = 5
# Stock's check box artwork, ICO_MENU_CHECKBOX_ON (0xff000125) and ICO_MENU_CHECKBOX_OFF (0xff0004c1) by the
# firmware's own icon name routine: the page publishes a box as one code point whose low 12 bits are the artwork's
# id.
BOXES = {0x125: True, 0x4c1: False}
STOCK_PAGES = (
    (('SCREEN SET-UP', 'DISP. CUSTOM SETTING'),
     (('FRAMING GUIDELINE', False), ('ELECTRONIC LEVEL', False), ('FOCUS FRAME', True),
      ('AF DISTANCE INDICATOR', False), ('MF DISTANCE INDICATOR', True), ('HISTOGRAM', False),
      ('LIVE VIEW HIGHLIGHT ALERT', False), ('SHOOTING MODE', True))),
    (('SCREEN SET-UP', 'LARGE INDICATORS DISP. SETTING', 'Expo. DISP.'),
     (('S-SPEED', True), ('APERTURE', True), ('Expo. Comp.(Digit)', False), ('ISO', True))),
    (('BUTTON/DIAL SETTING', 'LOCK', 'FUNCTION SELECTION'),
     (('FOCUS MODE', False), ('APERTURE', False), ('SHUTTER SPEED', False), ('ISO', False),
      ('EXP. COMPENSATION', False), ('DRIVE MODE', False), ('METERING MODE', False), ('OIS/IS MODE', False))),
)
LISTED = 4      # every page lists at least this many of its first rows


def _boxes(camera):
    """The listed rows as (caption, checked): checked is None for a row that shows no box."""
    return [(label, BOXES.get(ord(value) & 0xfff) if len(value) == 1 else None)
            for label, value in nav.window(camera)]


@walkthrough('Read the check boxes of the SET UP pages on the X-T3', role='test')
def check_boxes(camera, guide):
    nav.open_page(camera)
    nav.rail_to(camera, SET_UP)
    for path, stock in STOCK_PAGES:
        for group in path:
            nav.enter_group(camera, group)
        shown = _boxes(camera)
        with guide.step(f'{path[-1]} shows the boxes stock shows',
                        ', '.join(label for label, checked in shown if checked)):
            listed = min(len(shown), len(stock))
            assert listed >= LISTED and tuple(shown[:listed]) == stock[:listed], shown
        for _ in path:
            nav.leave_group(camera)
    nav.close_page(camera)
