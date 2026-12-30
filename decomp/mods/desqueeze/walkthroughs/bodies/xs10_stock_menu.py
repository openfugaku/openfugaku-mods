"""X-S10 3.11: I.Q. > DESQUEEZE on the stock menu, every value through the keypad, and the live view it fits.

The X-S10 runs no Focal page: lib/menu/xpp places the declared row in the stock I.Q. list and opens a value popup whose rows are keyed by choice
index (`emulator.viewer.xt4_212.stock_menu.StockMenu.entry`). MENU/OK on a popup row applies it through the engine's
commit; each choice is then read back from the screen setting shape_desqueeze (0 OFF, else the factor
in hundredths). The row ends on the value it started on.

The live view guide picks 1.50X, goes back to REC and waits for display_layer_commit to commit a display: the
replaced source-size call (video_layer.c, the X-S10's sites from its target defines) records each display shadow it
fitted in lib/screen/xp4/live-stretch's `fitted`. The guide reads that shadow and checks the fit: the width and source are stock's,
the output height is the source height divided by the factor, centered, and the vertical step stretches the whole
source over it.
"""
import struct

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511.focal_nav import local_symbol, mod_int
from emulator.viewer.xt4_212.stock_menu import StockMenu

# lib/shape-state/include/fm_desqueeze_choices.h.
LABELS = ('OFF', '1.25X', '1.33X', '1.50X', '1.60X', '1.80X', '2.00X')
RATIOS = (0, 125, 133, 150, 160, 180, 200)
LIVE_VIEW_ROW = 3   # 1.50X
# lib/screen/xp4/live-stretch: struct fitted {shadow, origin, size, steps}, SHADOWS of them; the shadow words it fits.
FITTED = struct.Struct('<IIII')
SHADOWS = 3
SHADOW_SOURCE, SHADOW_ORIGIN, SHADOW_SIZE, SHADOW_STEPS = 0x15c, 0x160, 0x164, 0x168
UNITY_STEP = 0x1000


def _row(ratio):
    return RATIOS.index(ratio) if ratio in RATIOS else 0


def _choose(camera, guide, menu, key, popup, row):
    menu.open()
    with guide.step('Choose I.Q. > DESQUEEZE'):
        menu.highlight_key(key, 'DESQUEEZE')
        page = menu.node()
        assert menu.open_highlighted() == popup, 'DESQUEEZE popup'
        assert menu.keys() == list(range(len(LABELS))), menu.keys()
    with guide.step(f'Choose {LABELS[row]}'):
        menu.highlight_choice(row)
        menu.apply(page)
        assert mod_int(camera, 'shape_desqueeze') == RATIOS[row], (LABELS[row], mod_int(camera, 'shape_desqueeze'))
    menu.close()


@walkthrough('Choose DESQUEEZE on the X-S10', role='test')
def desqueeze_row(camera, guide):
    menu = StockMenu(camera)
    key, popup = menu.entry('shape_desqueeze_item')
    original = _row(mod_int(camera, 'shape_desqueeze'))
    for row in [row for row in range(len(LABELS)) if row != original] + [original]:
        _choose(camera, guide, menu, key, popup, row)
    assert _row(mod_int(camera, 'shape_desqueeze')) == original


def _fitted(camera):
    """(shadow, origin, size, steps) of each display shadow it last fitted."""
    base = local_symbol(camera, 'fitted')
    rows = [FITTED.unpack_from(camera.read(base + FITTED.size * i, FITTED.size)) for i in range(SHADOWS)]
    return [row for row in rows if row[0]]


@walkthrough('DESQUEEZE 1.50X fits the X-S10 live view', role='test')
def desqueeze_live_view(camera, guide):
    menu = StockMenu(camera)
    key, popup = menu.entry('shape_desqueeze_item')
    original = _row(mod_int(camera, 'shape_desqueeze'))
    _choose(camera, guide, menu, key, popup, LIVE_VIEW_ROW)
    with guide.step('Back to the live view'):
        camera.return_to_shooting()
        camera.wait_until(lambda: _fitted(camera), 'a fitted display commit', seconds=10)
    ratio = RATIOS[LIVE_VIEW_ROW]
    with guide.step('The video layer keeps the whole picture at its corrected shape'):
        for shadow, origin, size, steps in _fitted(camera):
            words = {offset: camera.u32(shadow + offset)
                     for offset in (SHADOW_SOURCE, SHADOW_ORIGIN, SHADOW_SIZE, SHADOW_STEPS)}
            # The fitted words are still the shadow's: stock writes them to the LCDC after the hook.
            assert (words[SHADOW_ORIGIN], words[SHADOW_SIZE], words[SHADOW_STEPS]) == (origin, size, steps), (
                hex(shadow), words)
            source_width, source_height = words[SHADOW_SOURCE] & 0xfff, words[SHADOW_SOURCE] >> 16 & 0xfff
            width, height = size & 0xfff, size >> 16 & 0xfff
            step_x, step_y = steps & 0x7fff, steps >> 16 & 0x7fff
            fitted = (source_height * 100 + ratio // 2) // ratio
            assert (width, height) == (source_width, fitted), (hex(shadow), source_width, source_height, width, height)
            assert step_x == UNITY_STEP and step_y == source_height * UNITY_STEP // fitted, (hex(shadow), hex(steps))
            assert (origin >> 16 & 0x1fff) >= (source_height - fitted) // 2, (hex(shadow), hex(origin))
    _choose(camera, guide, menu, key, popup, original)
