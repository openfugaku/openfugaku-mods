"""Native navigation of the X-T3 Focal TONE CURVE screen (focalized-ui/xt3_tone_curve.c) for walkthroughs, and the
values the camera holds. Values are in units of the screen's step: half steps in a build with tone-steps, else whole
steps. `real` reads them apart from the screen: the stock key in the settings bank, and tone-steps' own state."""
import struct

from emulator.viewer.xt3_511 import focal_nav as nav

AXES = ('HIGHLIGHTS', 'SHADOWS')
ROWS = ('HIGHLIGHT TONE', 'SHADOW TONE')     # stock's rows, which tone-curve replaces
HIGHEST, LOWEST = 4, -2
# settings_bank0 bytes of HIGHLIGHT TONE (property 0x31e) and SHADOW TONE (0x320): the stock key, 0..6 = +4..-2. Found
# on the emulator as the bytes of the bank that follow each whole step of one axis.
STOCK_KEYS = (0x2c4, 0x2c6)
# struct tone_steps_xp4: enabled[2], value[2]; value is an extra key, 10..15 = +3.5, +2.5 .. -1.5
EXTRA_KEYS = range(10, 16)


def state(camera):
    return camera.focalized_ui_menu.tone_curve_state(camera.board)


def unit(camera):
    return 2 if 'tone_steps_xt3' in camera.symbols else 1


def real(camera, axis):
    bank = int(camera.target['audit']['persistent']['settings_bank0']['address'], 16)
    stock = HIGHEST - camera.read(bank + STOCK_KEYS[axis], 1)[0]
    assert LOWEST <= stock <= HIGHEST, stock
    if unit(camera) == 1:
        return stock
    words = struct.unpack('<4I', camera.read(camera.mod_address('tone_steps_xt3'), 16))
    enabled, key = words[axis], words[2 + axis]
    if not enabled:
        assert key not in EXTRA_KEYS, (AXES[axis], key)
        return 2 * stock
    assert key in EXTRA_KEYS, (AXES[axis], key)
    half = 7 - 2 * (key - EXTRA_KEYS.start)
    # the stock value stays the whole step next to the half step toward zero
    assert int(half / 2) == stock, (AXES[axis], half, stock)
    return half


def text(camera, value):
    """A value as the screen and the row write it: +1.5, 0, -1."""
    return f'{value / unit(camera):+g}' if value else '0'


def summary(camera, highlight, shadow):
    return f'H{text(camera, highlight)} S{text(camera, shadow)}'


def check(camera, highlight, shadow):
    """The screen and the camera hold these values."""
    expected = (highlight, shadow)
    current = state(camera)
    assert tuple(current.value) == expected, (tuple(current.value), expected)
    assert (real(camera, 0), real(camera, 1)) == expected, (real(camera, 0), real(camera, 1), expected)


def open_screen(camera, row='TONE CURVE'):
    """MENU/OK on `row`: the screen opens on the values the camera holds. Without tone-curve the stock rows of `ROWS`
    open it, each on its own scale."""
    nav.goto_row(camera, row)
    camera.press('menu_ok', until=lambda: state(camera).open == 1, description='the TONE CURVE screen')
    assert camera.page_kind() == 'editor', camera.page_kind()
    assert state(camera).selected == (ROWS.index(row) if row in ROWS else 0), (row, state(camera).selected)
    check(camera, real(camera, 0), real(camera, 1))


def close_screen(camera, key, highlight, shadow, row='TONE CURVE'):
    """MENU/OK keeps the values, BACK restores those the screen opened with; `row` then shows them."""
    camera.press(key, until=lambda: state(camera).open == 0, description='the TONE CURVE screen to close')
    check(camera, highlight, shadow)
    shown = text(camera, (highlight, shadow)[ROWS.index(row)]) if row in ROWS else summary(camera, highlight, shadow)
    nav.wait_row_shows(camera, row, shown)


def select(camera, axis):
    if state(camera).selected != axis:
        camera.press('right' if axis else 'left', until=lambda: state(camera).selected == axis, description=AXES[axis])


def step(camera, direction):
    """UP (1) or DOWN (-1) once: the chosen axis moves one step, as one apply, and the other axis stays."""
    before = state(camera)
    axis = before.selected
    expected = list(before.value)
    expected[axis] += direction
    camera.press('up' if direction > 0 else 'down', until=lambda: state(camera).value[axis] == expected[axis],
                 description=f'{AXES[axis]} {text(camera, expected[axis])}')
    assert state(camera).apply_count == before.apply_count + 1, (before.apply_count, state(camera).apply_count)
    check(camera, *expected)


def move_to(camera, axis, value):
    select(camera, axis)
    while state(camera).value[axis] != value:
        step(camera, 1 if value > state(camera).value[axis] else -1)


def walk_axis(camera, guide, axis):
    """Every value of `axis`, up to the highest and down to the lowest, then no further."""
    select(camera, axis)
    seen = {state(camera).value[axis]}
    highest, lowest = HIGHEST * unit(camera), LOWEST * unit(camera)
    for direction, end in ((1, highest), (-1, lowest)):
        while (value := state(camera).value[axis]) != end:
            with guide.step(f'Choose TONE CURVE > {AXES[axis]} > {text(camera, value + direction)}'):
                step(camera, direction)
            seen.add(value + direction)
        before = state(camera)
        camera.press('up' if direction > 0 else 'down', until=False)
        assert state(camera).apply_count == before.apply_count, 'a step past the end of the scale'
        check(camera, *before.value)
    assert seen == set(range(lowest, highest + 1)), seen
