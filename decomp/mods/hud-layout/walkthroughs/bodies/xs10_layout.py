"""X-S10 3.11: I.Q. > HUD LAYOUT in the Focal menu, PHONE and STOCK through the keypad, each checked on the
standard shooting display.

HUD LAYOUT is an I.Q. row (lib/menu-shooting), which the Focal page lists on its first tab. After each apply the
guide closes the page, brings the LCD to the standard display with DISP/BACK and checks the screen (720x480, the
UILIB layout of screen 0x36, `lib/stock-display/xp4/corners`): STOCK draws the battery at the end of the information bar and the
film simulation in the right column; PHONE draws the battery at the top right and the film simulation in the bottom
right corner, and nothing of either at the stock places. The filter's per-move counters (`FM_StockDisplay_cornerMoves`) grow
only under PHONE. PHONE is the default (decode.c), so the camera starts and ends on it."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311 import focal_nav as nav

ITEM = 'hud_layout_item'
VALUE = 'hud_layout_phone'
ROW = 'HUD LAYOUT'
# (caption, choice, hud_layout_phone) in the row's order (choices.h).
CHOICES = (('STOCK', 0, 0), ('PHONE', 1, 1))
# Boxes (left, top, right, bottom) of the 720x480 frame.
STOCK_BOXES = dict(battery=(587, 444, 617, 458), film=(682, 168, 718, 204))
PHONE_BOXES = dict(battery=(634, 18, 664, 32), film=(682, 434, 718, 470))
# White pixels the stock artwork shows in its box (the emulated battery at 73% and the film icon hold 149 and 411).
INK = dict(battery=60, film=150)
# The standard display: the information bar (dark, 86/86/86 under the drive and ISO items) over live view.
BAR = (200, 440, 440, 462)
DISP_PRESSES = 4


def _light(camera, box):
    return sum(1 for pixel in camera.pixels(box) if min(pixel) >= 180)


def _standard(camera):
    """The frame shows the standard display: the information bar is drawn and the frame is not the black INFO
    display."""
    bar = camera.pixels(BAR)
    dark = sum(1 for pixel in bar if max(pixel) <= 100)
    centre = camera.pixels((358, 238, 362, 242))
    return dark * 2 > len(bar) and min(min(pixel) for pixel in centre) > 60


def _to_standard(camera, guide):
    # The closed menu's REC screen; no new frame is awaited (the LCD scans out only what changed).
    record = camera.catalog.modes['record']
    camera.wait_until(lambda: camera.mode() == record and camera._drawn(), 'the REC screen', seconds=5)
    for _ in range(DISP_PRESSES):
        if _standard(camera):
            return
        camera.press('back', until=False)
        try:
            camera.wait_until(lambda: _standard(camera), 'the standard display', seconds=2)
        except TimeoutError:
            continue
    assert _standard(camera), 'DISP/BACK did not reach the standard display'


def _layout(camera):
    """{item: (light pixels at the stock box, at the PHONE box)}."""
    return {item: (_light(camera, STOCK_BOXES[item]), _light(camera, PHONE_BOXES[item])) for item in INK}


def _drawn(camera, phone):
    found = _layout(camera)
    return all((here >= INK[item] and there == 0) if not phone else (here == 0 and there >= INK[item])
               for item, (here, there) in found.items())


@walkthrough('Choose HUD LAYOUT on the X-S10', role='test')
def layout_row(camera, guide):
    original = camera.mod_value(VALUE)
    assert original in (0, 1), original
    order = [choice for choice in CHOICES if choice[2] != original] + [c for c in CHOICES if c[2] == original]
    for label, row, stored in order:
        nav.open_page(camera)
        if nav.state(camera).tab:
            nav.rail_to(camera, 0)          # I.Q. is the first tab
        nav.open_picker(camera, ROW)
        assert nav.picker_item(camera) == ITEM, nav.picker_item(camera)
        with guide.step(f'Choose I.Q. > {ROW} > {label}'):
            nav.apply_choice(camera, row)

        def verify(camera, guide, label=label, stored=stored):
            with guide.step(f'HUD LAYOUT is {label}'):
                nav.wait_row_shows(camera, ROW, label)
                assert camera.mod_value(VALUE) == stored, (label, camera.mod_value(VALUE))
            # Counted before the page closes: the REC screen it closes to is the first redraw of the new layout.
            moves = [camera.mod_value('FM_StockDisplay_cornerMoves'), camera.mod_value('FM_StockDisplay_cornerMoves', 8) >> 32]
            nav.close_page(camera)
            _to_standard(camera, guide)
            phone = stored == 1
            try:
                camera.wait_until(lambda: _drawn(camera, phone), f'the {label} layout', seconds=4)
            except TimeoutError:
                pass
            with guide.step('The battery is at the top right and the film simulation in the bottom right corner'
                            if phone else
                            'The battery ends the information bar and the film simulation is in the right column'):
                found = _layout(camera)
                assert _drawn(camera, phone), (label, found)
                after = [camera.mod_value('FM_StockDisplay_cornerMoves'), camera.mod_value('FM_StockDisplay_cornerMoves', 8) >> 32]
                grew = [b > a for a, b in zip(moves, after)]
                assert grew == ([True, True] if phone else [False, False]), (label, moves, after)
                guide.report.setdefault('hud_layout_states', []).append(
                    dict(choice=label, light=found, moves=after, screenshot=guide.report['steps'][-1].get('screenshot')))
        camera.verify_option(ITEM, row, verify)
    assert camera.mod_value(VALUE) == original
