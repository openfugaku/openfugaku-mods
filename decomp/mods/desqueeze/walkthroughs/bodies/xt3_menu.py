"""X-T3 5.11: I.Q. > SHAPE & ASPECT > DESQUEEZE, every value through the keypad, and the REC live view's video
layer letterboxed by the selected factor."""
import struct

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built

from emulator.viewer.xt3_511 import focal_nav as nav

# Row r of the picker is shape_desqueeze RATIOS[r] (hundredths; 0 is OFF).
RATIOS = [0, 125, 133, 150, 160, 180, 200]
UNITY = 0x1000
PAGE = 'SHAPE & ASPECT'
# lib/screen/xp4/live-stretch's `fitted`: per display register shadow it fitted, {shadow, origin, size, steps}.
SLOTS, SLOT_BYTES = 3, 16
# Shadow word offsets of the video layer: source size, output origin, output size, sampling steps.
SOURCE, ORIGIN, SIZE, STEPS = 0x15c, 0x160, 0x164, 0x168


@needs_built('focalized-ui')
@walkthrough('Choose DESQUEEZE on the X-T3', role='test')
def desqueeze_row(camera, guide):
    nav.open_page(camera)
    nav.enter_group(camera, PAGE)
    choices = nav.walk_picker(camera, guide, 'DESQUEEZE', lambda: nav.mod_int(camera, 'shape_desqueeze'),
                              lambda index: RATIOS[index])
    assert choices == ['OFF', '1.25X', '1.33X', '1.50X', '1.60X', '1.80X', '2.00X'], choices
    nav.close_page(camera)
    assert camera.focal_health().error == 0


def fitted(camera):
    """The shadows the live view part holds fitted geometry for, as {shadow: (origin, size, steps)}."""
    base = nav.local_symbol(camera, 'fitted')
    rows = (struct.unpack('<4I', camera.read(base + SLOT_BYTES * i, SLOT_BYTES)) for i in range(SLOTS))
    return {row[0]: row[1:] for row in rows if row[0]}


def layer(camera, shadow):
    """(x, y, width, height, source width, source height, step x, step y) from a register shadow."""
    source, origin, size, steps = (camera.u32(shadow + offset) for offset in (SOURCE, ORIGIN, SIZE, STEPS))
    return (origin & 0x1fff, origin >> 16 & 0x1fff, size & 0xfff, size >> 16 & 0xfff,
            source & 0xfff, source >> 16 & 0xfff, steps & 0x7fff, steps >> 16 & 0x7fff)


def choose(camera, choice):
    nav.open_page(camera)
    nav.enter_group(camera, PAGE)
    nav.choose_label(camera, 'DESQUEEZE', choice)
    nav.wait_row_shows(camera, 'DESQUEEZE', choice)
    nav.close_page(camera)


@needs_built('focalized-ui')
@walkthrough('DESQUEEZE letterboxes the REC live view on the X-T3', role='test')
def desqueeze_live_view(camera, guide):
    with guide.step('Choose DESQUEEZE > 1.33X and return to the live view'):
        choose(camera, '1.33X')
        camera.wait_until(lambda: fitted(camera), 'the live view video layer to be fitted')
    for shadow, words in fitted(camera).items():
        # Stock writes the shadow's words to the LCDC: they are still the fitted ones.
        assert tuple(camera.u32(shadow + offset) for offset in (ORIGIN, SIZE, STEPS)) == words, hex(shadow)
        x, y, width, height, source_width, source_height, step_x, step_y = layer(camera, shadow)
        assert width == source_width and step_x == UNITY, (hex(shadow), width, source_width, step_x)
        assert height == (source_height * 100 + 133 // 2) // 133, (hex(shadow), height, source_height)
        assert step_y == source_height * UNITY // height, (hex(shadow), step_y)
    shadows = {shadow: layer(camera, shadow) for shadow in fitted(camera)}
    with guide.step('Choose DESQUEEZE > OFF and return to the live view'):
        choose(camera, 'OFF')
        camera.wait_until(lambda: not fitted(camera), 'the live view video layer to be stock again')
    for shadow, (x, y, width, height, source_width, source_height, _, _) in shadows.items():
        stock = layer(camera, shadow)
        # Stock's 1:1 layer is back, and the fitted one was centered in it.
        assert stock[2:] == (source_width, source_height, source_width, source_height, UNITY, UNITY), stock
        assert (x, y) == (stock[0], stock[1] + (source_height - height) // 2), (hex(shadow), (x, y), stock)
    assert nav.mod_int(camera, 'shape_desqueeze') == 0
    assert camera.focal_health().error == 0
