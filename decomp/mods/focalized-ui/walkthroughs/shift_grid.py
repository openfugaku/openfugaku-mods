"""Verify the white balance mode artwork in the shared shift title."""
from functools import lru_cache
import struct

import numpy as np
from fujimod.walkthroughs import walkthrough


@lru_cache(maxsize=16)
def _resident_coverage(data):
    from tools import gvff

    raw = bytearray(data)
    paints = struct.unpack_from('<I', raw, 24)[0]
    # The title draws stock artwork in its menu place's paints
    # (stock_artwork_paints_x70_110.h): black ink white, the white plate and
    # red outline transparent. The first path is the bounds.
    struct.pack_into('<I', raw, 56 + paints * 36, 0)
    for index in range(paints):
        at = 56 + index * 36 + 8
        ink = struct.unpack_from('<3f', raw, at) == (0., 0., 0.)
        struct.pack_into('<4f', raw, at, 1., 1., 1., 1. if ink else 0.)
    vector = gvff.GVFF.parse(raw)
    source_width, source_height = vector.size
    height = 35  # shared title artwork uses this theme's text size
    # Stock lays the overlay out 640 units wide on the 720-pixel LCD.
    width = round(source_width * height * 720 / (source_height * 640))
    return np.asarray(gvff.render(vector, size=(width, height)).getchannel('A')) / 255.


def _mode_artwork(camera, key):
    from .live_picker import AMBIENCE_PRIORITY, WHITE_PRIORITY

    if key in (WHITE_PRIORITY, AMBIENCE_PRIORITY):
        from tools.focalized_ui import icons
        name = 'wb_white_priority' if key == WHITE_PRIORITY else 'wb_ambience_priority'
        icon = icons.compile_svg(icons.SVG_ROOT / (name + '.svg'))
        alpha = icons.render_icon(icon, 35).getchannel('A')
        return 0xfe000000 | icon.icon_id, np.asarray(alpha) / 255.

    children = camera.word(camera.symbols['ui_shooting_menu_node'] + 0x18)
    node = 0
    for index in range(100):
        row = camera.word(children + index * 8)
        if row == 0x7ffffffe:
            break
        if row == 0x1f:
            node = camera.word(children + index * 8 + 4)
            break
    assert node
    choices, records = (camera.word(node + offset) for offset in (0x18, 0x1c))
    raw = next(index for index in range(100) if camera.word(choices + index * 8) == key)
    resource = camera.word(records + raw * 32 + 20)
    assert resource >> 24 == 0xff, hex(resource)
    resources = camera._menu_references().resources
    return resource, _resident_coverage(bytes(resources.vectors[resource].read(resources.image)))


def assert_title_icon(camera, guide, key=0):
    from emulator.viewer.graphics_memory import compose_graphics
    from .hero import _setting_value
    from .live_picker import stock_key

    assert _setting_value(camera, camera.setting_name('UI_SETP_WB')) == stock_key(key)
    resource, coverage = _mode_artwork(camera, key)
    camera.capture()
    scanout = guide.report['captures'][-1]['output_metadata']['scanout']
    graphics = compose_graphics(camera.board.native.physical_inspect, 720, 480, scanout['graphics'])
    pixels = np.asarray(graphics)[0:48, 500:720]
    def light(rgba):
        return (np.min(rgba[..., :3], axis=-1) >= 100) & (rgba[..., 3] >= 150)
    actual = light(pixels)
    # The white ink is composed over the title bar and read like the screen.
    bar = np.median(pixels[:, :40].reshape(-1, 4), axis=0)
    ink = coverage[..., None]
    expected = light(np.concatenate([255. * ink[..., :1].repeat(3, -1) + bar[:3] * (1 - ink),
                                     255. * ink + bar[3] * (1 - ink)], axis=-1))
    height, width = expected.shape

    def near(mask):
        padded = np.pad(mask, 1)
        return np.logical_or.reduce([padded[1 + dy:1 + dy + mask.shape[0], 1 + dx:1 + dx + mask.shape[1]]
                                     for dy in (-1, 0, 1) for dx in (-1, 0, 1)])

    # Thin strokes rasterize a pixel apart: each lit pixel, drawn or expected,
    # must lie within a pixel of the other.
    near_actual = near(actual)
    best = 0.
    for dy in (-1, 0, 1):
        for dx in (-1, 0, 1):
            reference = np.zeros(actual.shape, dtype=bool)
            x, y = 688 - width - 500 + dx, (48 - height) // 2 + dy
            reference[y:y + height, x:x + width] = expected
            drawn = np.count_nonzero(actual & near(reference)) / max(np.count_nonzero(actual), 1)
            shown = np.count_nonzero(reference & near_actual) / max(np.count_nonzero(reference), 1)
            best = max(best, min(drawn, shown))
    assert best >= .95, ('WB SHIFT title must draw this mode\'s icon', key, hex(resource), best)
    guide.report.setdefault('shift_title_icons', []).append(
        dict(key=key, resource=hex(resource), mask_overlap=best))


@walkthrough('Show every WB mode icon in the WB SHIFT title')
def modes(camera, guide):
    from .hero import _press_focalized_ui
    from .live_picker import move_to, wb_keys
    from .submenu_types import WHITE_BALANCE, _shift_input, _shift_values

    camera.open_menu_item(WHITE_BALANCE)
    keys = [row['value'] for row in camera.menu()['raw_items']]
    assert keys == wb_keys(camera)
    for index, key in enumerate(keys):
        move_to(camera, index)
        if key == 3:  # Color Temperature has its own wheel before WB SHIFT.
            _shift_input(camera, 'right', 'the Kelvin wheel',
                         lambda page: page.popup_open and page.popup_count == 31)
        _shift_input(camera, 'right', 'WB SHIFT for the selected mode',
                     lambda page: bool(page.editor_open))
        with guide.step('WB SHIFT mode icon: ' + str(key), hold=.05):
            assert_title_icon(camera, guide, key)
            _shift_values(camera)
        _press_focalized_ui(camera, 'back', 'white balance after reviewing its shift title',
            predicate=lambda page: page.popup_open and not page.editor_open, settle=True)
        if key == 3:
            _press_focalized_ui(camera, 'back', 'white balance after reviewing color temperature',
                predicate=lambda page: page.popup_open and page.popup_count == len(keys)
                    and page.popup_focused == index, settle=True)
