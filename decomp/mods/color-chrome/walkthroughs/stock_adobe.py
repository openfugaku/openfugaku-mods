"""COLOR CHROME on a stock film at COLOR SPACE Adobe RGB. The still holds Adobe RGB codes, the X100VI's working codes,
so the pass applies the working-code node law to them as they are, with no conversion around it: the photograph's
luma drop from its COLOR CHROME OFF photograph follows lib/color-chrome's node law on that photograph's pairs, and the
pass takes the row kernel's time."""
from functools import cache
from io import BytesIO

import numpy as np
from PIL import Image

from fujimod.walkthroughs import ref, walkthrough
from tools import still_timing_record
from tools.walkthroughs.developed_effects import _jpeg_of
from tools.walkthroughs.films.catalog import catalog
from tools.walkthroughs.films.choices import choose_film
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice, manual_focus
from tools.walkthroughs.target import built, stock_menus, stock_setting_ids, stock_setting_row

from decomp.mods.lib.color_chrome import law  # noqa: E402

CHROME = 100                                    # lib/still-passes order
WIDTH, HEIGHT = 4896, 3264
ADOBE_RGB = 1


def _color_space(firmware):
    """The body's COLOR SPACE row and its choice-menu code."""
    row = stock_setting_row('ui_setup_menu_node', 'UI_SETP_COLOR_SPACE', firmware=firmware)
    menus = stock_menus(firmware)
    child = menus.row(menus.pointer(row.menu, row.via), row.key)['child']
    code = menus.nodes[child]['code']
    wanted = stock_setting_ids(firmware)['UI_SETP_COLOR_SPACE']
    assert menus.nodes[child]['setting'] == wanted, (firmware, code, wanted)
    return row, code


@cache
def scene_rgb():
    """A hue wheel over a luma ramp."""
    yy, xx = np.mgrid[0:HEIGHT, 0:WIDTH].astype(np.float32)
    h = 2 * np.pi * xx / WIDTH
    luma = 20 + 200 * yy / HEIGHT
    rgb = np.stack([luma * (1 + 0.5 * np.cos(h + k * 2.094)) / 1.5 for k in range(3)], -1)
    return np.clip(rgb, 0, 255).astype(np.uint8).tobytes()


def _photograph(camera):
    data = camera.card_file(_jpeg_of(camera, camera.take_photo())['path'])
    image = Image.open(BytesIO(data))
    image.draft('YCbCr', image.size)
    record = still_timing_record.read(camera)
    return np.asarray(image, np.float32), record['passes'].get(CHROME, 0)


def _set_adobe_rgb(camera, guide):
    row, code = _color_space(camera.catalog.firmware_id)
    camera.open_menu_item(row)
    with guide.step('COLOR SPACE Adobe RGB'):
        camera.select_menu_item(ref(menu=code, key=ADOBE_RGB, via=row))
    camera.press('ok', navigation=True)
    camera.return_to_shooting()


def _still_color_space(camera):
    """The latest still's COLOR SPACE from its options snapshot (0x10c: 1 Adobe RGB)."""
    import struct
    from tools.bringup.still_film_inputs import layout
    from tools.walkthroughs.films.observe import memory
    native = layout(camera.catalog.firmware_id)
    return struct.unpack_from('<I', memory(camera, native.options, native.snapshot_bytes), 0x10c)[0]


if built('color-chrome') and built('film-sims'):
    @still_capture_inputs
    @walkthrough('PROVIA at Adobe RGB with COLOR CHROME and FX BLUE STRONG')
    def provia_adobe_rgb(camera, guide):
        manual_focus(camera, guide)
        _set_adobe_rgb(camera, guide)
        camera.prepare_still_capture()
        with guide.fixture('A hue wheel over a luma ramp'):
            camera.board.set_scene_rgb(WIDTH, HEIGHT, scene_rgb())
        index = next(i for i, film in enumerate(catalog(camera).films) if film.label.startswith('PROVIA'))
        choose_film(camera, guide, index)
        camera.return_to_shooting()
        off, _ = _photograph(camera)
        assert _still_color_space(camera) == ADOBE_RGB, 'the still developed at Adobe RGB'
        for item in ('color_chrome_effect_item', 'color_chrome_blue_item'):
            apply_menu_choice(camera, guide, item, 2, 'STRONG')
        camera.return_to_shooting()
        single, counts = _photograph(camera)
        pairs = np.rint(np.stack([off[:, 0::2, 0], off[:, 1::2, 0], (off[:, 0::2, 1] + off[:, 1::2, 1]) / 2,
                                  (off[:, 0::2, 2] + off[:, 1::2, 2]) / 2], -1)).astype(np.uint8)
        predicted = law.apply(pairs, *law.tables(law.config(law.load(), 2, 2, working=True)))[..., :2]
        expected = pairs[..., :2].astype(np.float32) - predicted
        drop = np.stack([off[:, 0::2, 0] - single[:, 0::2, 0], off[:, 1::2, 0] - single[:, 1::2, 0]], -1)
        found = guide.report['comparison'] = dict(
            chrome_ms=counts / 3000, status=camera.word(camera.symbols['color_chrome_last_status']),
            mean_drop=float(drop.mean()), predicted_drop=float(expected.mean()),
            drop_error=float(np.abs(drop - expected).mean()))
        with guide.step('The node law on the Adobe RGB codes'):
            assert found['status'] in (0, 3), ('COLOR CHROME applied', found)
            assert found['predicted_drop'] > 0.2, ('the scene has saturated colors', found)
            assert abs(found['mean_drop'] - found['predicted_drop']) <= 0.1 + 0.01 * found['predicted_drop'], found
            # The prediction starts from the decoded JPEG, not the camera's working codes: its rounding grows with
            # the drop (X70 1.10: 0.57 on a 30.7 drop).
            assert found['drop_error'] < 0.5 + 0.02 * found['predicted_drop'], ('per pixel, the law', found)
