"""NUMBER OF TIMES infinity through native stock and Focalized editors."""
from io import BytesIO

import numpy as np
from PIL import Image

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.menu_labels import new_style
from tools.walkthroughs.target import stock_setting_row

INFINITY = 0xffff
SETTING_TIMES = {'x70-110': 0x17d, 'xe2-411': 0x17b, 'xe2s-111': 0x17b}
INTERVAL = stock_setting_row('ui_shooting_menu_node', 'UI_SETP_INTERVAL')
FEATURE_KEY = 330
# The selected value's plate on the 720x480 capture (stock 999 ink 520..579 x 235..272).
PLATE = (519, 217, 585, 288)


def observe(camera, *, stock_artwork=True):
    """Every NUMBER OF TIMES write and every infinity sign the picker draws."""
    from fujimod.emulator import registers
    writes, signs = [], []
    sign = camera.symbols['FM_IntervalEndless_infinity'] & ~0x40000000
    setting = SETTING_TIMES[camera.catalog.firmware_id]

    def write(cpu):
        if cpu.reg_read(registers.R0) == setting:
            writes.append(cpu.reg_read(registers.R1))

    def draw(cpu):
        stack = cpu.reg_read(registers.SP)
        resource = int.from_bytes(bytes(camera.board.read_memory(stack, 4, 0)), 'little')
        if resource & ~0x40000000 == sign:
            signs.append(tuple(cpu.reg_read(registers.R0 + n) for n in range(4)))
    probes = [('ui_setting_set_current_profile_value_forward', write)]
    if stock_artwork:
        probes.append(('overlay_draw_resource_pixels', draw))
    for symbol, callback in probes:
        for alias in (0, 0x40000000):
            camera._probes.setdefault((camera.symbols[symbol] & ~0x40000000) + alias, []).append(callback)
    for core in (0, 1):
        camera.board.native.instruction_points(core, sorted(camera._probes))
    return writes, signs


def plate_ink(camera):
    """Width and height of the dark ink on the selected value's plate."""
    pixels = np.asarray(Image.open(BytesIO(camera.capture().png())).convert('L'))
    x0, y0, x1, y1 = PLATE
    ink = pixels[y0:y1, x0:x1] < 100
    ys, xs = np.nonzero(ink)
    return (0, 0) if not len(xs) else (int(xs.max() - xs.min() + 1), int(ys.max() - ys.min() + 1))


def open_number_of_times(camera, guide, title):
    interval = INTERVAL
    setting = SETTING_TIMES[camera.catalog.firmware_id]
    with guide.step(t'Choose {interval}'):
        camera.select_menu_item(interval)
    # Stock enters the hours field immediately and RIGHT advances each field;
    # Focalized UI's editor publishes its fields under the row's own setting.
    camera.press('right', navigation=True)
    focal = focal_editor(camera) is not None
    assert focal or camera.menu()['setting_id'] == setting - 3
    for _ in range(3):
        camera.press('right', navigation=True)
    with guide.step(title, 'Press the selector up or down to choose the number of shots.'):
        if focal:
            camera.wait_until(lambda: focal_times(camera) is not None, 'NUMBER OF TIMES focused', seconds=10)
        else:
            assert camera.menu()['setting_id'] == setting


def focal_editor(camera):
    """Focalized UI's open editor observation, or None."""
    ui = getattr(camera, 'focalized_ui_menu', None)
    seen = ui.observed(camera.board) if ui is not None and ui.open(camera.board) else None
    return seen if seen is not None and seen.editor else None


def focal_times(camera):
    """NUMBER OF TIMES in Focalized UI's editor while it has focus, or None."""
    seen = focal_editor(camera)
    return seen.editor_values[3] if seen is not None and seen.editor_field == 3 else None


def choose_times(camera, value, *, maximum=None):
    """Move NUMBER OF TIMES through the editor or stock selector."""
    if focal_editor(camera) is not None:
        current = focal_times(camera)
        assert current is not None, 'NUMBER OF TIMES must have focus'
        up, down = max(0, value - current), max(0, current - value)
        if maximum is not None:
            assert 1 <= current <= maximum and 1 <= value <= maximum
            up, down = (value - current) % maximum, (current - value) % maximum
        for _ in range(min(up, down) if maximum is not None else up + down):
            camera.press('up' if up < down or not down else 'down', navigation=True)
        assert focal_times(camera) == value
        return
    # Stock rows run 999 (row 0) to 1 (row 998).
    target = 999 - value
    while camera.menu()['cursor'] != target:
        camera.press('down' if camera.menu()['cursor'] < target else 'up', navigation=True)


def press(camera, guide, writes, signs, key, expected, title):
    del signs[:]
    camera.press(key, navigation=True)
    with guide.step(title):
        assert writes and writes[-1] == expected, (key, writes[-3:], expected)
        assert camera.menu()['cursor'] == (999 if expected == INFINITY else 999 - expected)
        width, height = plate_ink(camera)
        if expected == INFINITY:
            assert signs, 'the picker drew no infinity sign'
            # Our ribbon drawing is 60:27, widened 9/8 on the LCD, and
            # occupies 0.45 of the digit height.
            assert 2.0 < width / height < 2.8 and 14 <= height <= 20, (width, height)
        else:
            assert height > 30, (width, height)


def focal_infinity(camera, guide, writes):
    """Exercise the editor's published values, then its native setting write."""
    interval = INTERVAL

    def value(expected):
        return focal_times(camera) == expected

    def open_count():
        with guide.step(t'Choose {interval}', hold=0.4, still=False):
            camera.open_menu_item(interval)
            for _ in range(3):
                camera.press('right', navigation=True)
            camera.wait_until(lambda: focal_times(camera) is not None, 'NUMBER OF TIMES focused', seconds=10)

    open_count()
    current = focal_times(camera)
    assert 1 <= current <= 1000, current
    # Use the wheel's shorter native route; 999 reaches 1 through infinity.
    down, up = current - 1, 1001 - current
    for _ in range(min(down, up)):
        camera.press('down' if down <= up else 'up', navigation=True)
    assert value(1)
    for key, expected, title in (
            ('down', 1000, 'Press down from 1 for infinity'),
            ('down', 999, 'Press down again for 999'),
            ('up', 1000, 'Press up from 999 for infinity'),
            ('up', 1, 'Press up again for 1'),
            ('down', 1000, 'Choose infinity')):
        camera.press(key, navigation=True)
        with guide.step(title, still=title == 'Choose infinity'):
            assert value(expected), (key, expected)
    before = len(writes)
    camera.press('ok', navigation=True)
    with guide.step('Press MENU/OK to keep infinity', still=False):
        assert INFINITY in writes[before:], writes[before:]
    camera.press('back', navigation=True)
    camera.return_to_shooting()
    open_count()
    with guide.step('Infinity stays selected', still=False):
        assert value(1000)


@walkthrough('Choose infinity for NUMBER OF TIMES', role='hero', feature='interval_timer',
             hero=INTERVAL)
def infinity(camera, guide):
    writes, signs = observe(camera)
    if getattr(camera, 'focalized_ui_menu', None) is not None:
        return focal_infinity(camera, guide, writes)
    open_number_of_times(camera, guide, 'NUMBER OF TIMES')
    # Stock rows run 999 (row 0) to 1 (row 998); DOWN moves to the next row.
    for _ in range(998 - camera.menu()['cursor']):
        camera.press('down', navigation=True)
    assert camera.menu()['cursor'] == 998
    press(camera, guide, writes, signs, 'down', INFINITY, 'Press down from 1 for infinity')
    press(camera, guide, writes, signs, 'down', 999, 'Press down again for 999')
    press(camera, guide, writes, signs, 'up', INFINITY, 'Press up from 999 for infinity')
    press(camera, guide, writes, signs, 'up', 1, 'Press up again for 1')
    press(camera, guide, writes, signs, 'down', INFINITY, 'Choose infinity')
    camera.press('ok', navigation=True)
    with guide.step('Press MENU/OK to keep infinity'):
        assert writes[-1] == INFINITY
    camera.press('back', navigation=True)
    camera.return_to_shooting()
    del signs[:]
    open_number_of_times(camera, guide, 'Infinity stays selected')
    assert signs, 'the reopened picker drew no infinity sign'


def times_from_one(camera, guide, writes, signs, title):
    """Press down from 1; return the value NUMBER OF TIMES moves to."""
    for _ in range(998 - camera.menu()['cursor']):
        camera.press('down', navigation=True)
    assert camera.menu()['selected_item']['value'] == 1
    del signs[:]
    camera.press('down', navigation=True)
    with guide.step(title):
        return writes[-1]


def focal_times_from_one(camera, guide, writes, maximum, expected, title):
    choose_times(camera, 1, maximum=maximum)
    camera.press('down', navigation=True)
    with guide.step(title):
        assert focal_times(camera) == maximum
    before = len(writes)
    camera.press('ok', navigation=True)
    assert writes[before:] == [expected], writes[before:]


@walkthrough('HIDE FEATURES leaves the stock NUMBER OF TIMES')
def hidden(camera, guide):
    from tools.walkthroughs.framing.outcomes import apply_menu_choice
    focal = new_style(camera)
    writes, signs = observe(camera, stock_artwork=not focal)
    row = f'fm_feature_row_{FEATURE_KEY}'
    apply_menu_choice(camera, guide, row, 1, 'HIDE')
    camera.return_to_shooting()
    open_number_of_times(camera, guide, 'NUMBER OF TIMES while hidden')
    if focal:
        focal_times_from_one(camera, guide, writes, 999, 999, 'Hidden: down from 1 is 999')
    else:
        assert times_from_one(camera, guide, writes, signs, 'Hidden: down from 1 is 999') == 999
        assert not signs
    camera.press('back', navigation=True)
    camera.return_to_shooting()
    apply_menu_choice(camera, guide, row, 0, 'SHOW')
    camera.return_to_shooting()
    open_number_of_times(camera, guide, 'NUMBER OF TIMES offers infinity again')
    if focal:
        focal_times_from_one(camera, guide, writes, 1000, INFINITY, 'Shown: down from 1 is infinity')
    else:
        assert times_from_one(camera, guide, writes, signs, 'Shown: down from 1 is infinity') == INFINITY
        assert signs
