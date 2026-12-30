"""X-T20 IMAGE SIZE and ASPECT RATIO through the stock input graph."""
import json

import pytest

from decomp.mods.lib.menu.xpp.tests.xt20_menu import NODE, cursor, menu_state
from decomp.mods.lib.menu.xpp.tests.test_iq_pages import TAB_BAR, iq_camera, label_rows, press_once, rows  # noqa: F401
from decomp.mods.lib.menu.xpp.tests.test_setup_list import go_to
from decomp.mods.lib.menu.xpp.tests.xt20_camera import PRESETS as ASPECTS, PRESET_RATIOS as RATIOS

IMAGE_SIZE = 0xe8fa2c
BANK = 0x114c36c
INPUT_PIXEL = 0x1158d9d
SIZE_KEYS = (0x20, 0x21, 0x22)
STOCK_ASPECTS = tuple({(16, 9): 2, (1, 1): 3}.get(ratio, 1) for ratio in RATIOS)


def stock_size(camera):
    return (camera.word(INPUT_PIXEL) & 0xff, camera.word(INPUT_PIXEL + 4) & 0xff)


def saved_size(camera):
    return tuple(bytes(camera.board.read_physical(BANK + 0x11b, 2)))


def open_image_list(camera):
    press_once(camera, 'EXE_M')
    if camera.word(NODE) == TAB_BAR:
        go_to(camera, TAB_BAR, 0)
        press_once(camera, 'RIGHT')
    table = camera.word(NODE)
    assert rows(camera, table)[0][1] == IMAGE_SIZE
    return table


def choose(camera, parent, position, option, expected_cursor=None):
    go_to(camera, parent, position)
    table = rows(camera, parent)[position][1]
    press_once(camera, 'RIGHT')
    assert camera.word(NODE) == table, menu_state(camera)
    if expected_cursor is not None:
        assert cursor(camera) == expected_cursor
    go_to(camera, table, option)
    press_once(camera, 'EXE_M')
    assert camera.word(NODE) == parent, menu_state(camera)


def half_press_to_rec(camera):
    gpio = camera.board.native.xpp_gpio_input
    gpio('gpio', 0, 0, False)
    try:
        camera.run(70_000_000)
    finally:
        gpio('gpio', 0, 0, True)
    camera.run(70_000_000)
    assert not camera.word(NODE + 0x850) & 0xff, menu_state(camera)


@pytest.mark.parametrize('iq_camera', [('small', {'FUJIMOD/SETTINGS.JSN': json.dumps({
    'screen': {'aspect_ratio': {'width': 16, 'height': 9}},
}).encode()})], indirect=True, ids=['legacy-16-9'])
@pytest.mark.timeout(900, method='thread')
def test_native_size_and_aspect_matrix(iq_camera):
    camera = iq_camera
    camera.run(300_000_000)
    assert stock_size(camera) == (0, 2)
    assert saved_size(camera) == (0, 2)
    assert camera.aspect_ratio() == (3, 2)

    image = open_image_list(camera)
    aspect = rows(camera, image)[1][1]
    assert label_rows(camera, image)[1] == 'ASPECT RATIO'
    assert [key for key, _ in rows(camera, IMAGE_SIZE)] == list(SIZE_KEYS)
    assert label_rows(camera, aspect) == ASPECTS

    camera.run(200_000_000)
    camera.save(camera.root / 'iq-size-aspect.png')
    go_to(camera, image, 0)
    press_once(camera, 'RIGHT')
    assert camera.word(NODE) == IMAGE_SIZE and cursor(camera) == 0
    camera.run(300_000_000)
    camera.save(camera.root / 'image-size.png')
    press_once(camera, 'DISP_B')

    go_to(camera, image, 1)
    press_once(camera, 'RIGHT')
    assert camera.word(NODE) == aspect and cursor(camera) == RATIOS.index((16, 9))
    camera.run(300_000_000)
    camera.save(camera.root / 'aspect-ratio.png')
    go_to(camera, aspect, RATIOS.index((5, 4)))
    assert camera.aspect_ratio() == (5, 4)
    press_once(camera, 'DISP_B')
    assert stock_size(camera) == (0, 2)
    assert camera.aspect_ratio() == (3, 2)

    previous_aspect = RATIOS.index((16, 9))
    size = 0
    for index, (native, ratio) in enumerate(zip(STOCK_ASPECTS, RATIOS, strict=True)):
        choose(camera, image, 1, index, previous_aspect)
        assert stock_size(camera) == (size, native)
        assert camera.aspect_ratio() == (ratio if native == 1 else (3, 2))
        previous_aspect = index
        for next_size in (2, 1, 0):
            choose(camera, image, 0, next_size, size)
            size = next_size
            assert stock_size(camera) == (size, native)
            assert saved_size(camera) == (size, native)
    assert camera.word(camera.symbols['xpp_menu_status']) == 0


@pytest.mark.parametrize('iq_camera', ['small'], indirect=True)
@pytest.mark.timeout(420, method='thread')
def test_quick_size_keeps_its_stock_slot_and_aspect_is_assignable(iq_camera):
    from decomp.mods.lib.menu.xpp.tests.xt20_menu import leave_menu
    from decomp.mods.lib.menu.xpp.tests.xt20_menu import MOD_QUICK, QUICK_LIST, open_quick_list
    from decomp.mods.lib.menu.xpp.tests.xt20_menu import open_quick_screen, turn
    from decomp.mods.lib.menu.xpp.tests.test_stock_feel_quick import assignment_labels

    camera = iq_camera
    open_quick_screen(camera)
    press_once(camera, 'DOWN')
    press_once(camera, 'RIGHT')
    assert cursor(camera) == 5
    camera.run(300_000_000)
    camera.save(camera.root / 'quick-image-size-l.png')
    for size in (1, 2, 0):
        turn(camera, 1)
        assert stock_size(camera) == (size, 1)
        camera.save(camera.root / f'quick-image-size-{size}.png')
    press_once(camera, 'EXE_M')
    leave_menu(camera)

    open_quick_list(camera)
    choices = assignment_labels(camera)
    row = next(i for i, (key, label, _) in enumerate(choices) if key == MOD_QUICK and label == 'ASPECT RATIO')
    assert choices[row][2] != next(art for _, label, art in choices if label == 'IMAGE SIZE')
    go_to(camera, QUICK_LIST, row)
    press_once(camera, 'EXE_M')
    leave_menu(camera)
    open_quick_screen(camera)
    camera.run(300_000_000)
    camera.save(camera.root / 'quick-aspect-3-2.png')
    center = RATIOS.index((3, 2))
    to_widest = ((index, -1) for index in range(center - 1, -1, -1))
    to_narrowest = ((index, 1) for index in range(1, len(RATIOS)))
    for index, step in (*to_widest, *to_narrowest):
        aspect = STOCK_ASPECTS[index]
        turn(camera, step)
        assert stock_size(camera) == (0, aspect)
        assert camera.aspect_ratio() == (RATIOS[index] if aspect == 1 else (3, 2))
        camera.save(camera.root / f'quick-aspect-{index}.png')


@pytest.mark.parametrize('iq_camera', ['release'], indirect=True)
@pytest.mark.timeout(480, method='thread')
def test_release_fn_catalog_shows_the_aspect_glyph(iq_camera):
    from decomp.mods.lib.menu.xpp.tests.test_assignment_artwork import button_settings, fn_rows, select_assignment, selected_glyph
    from decomp.mods.lib.menu.xpp.tests.xt20_menu import BUTTON_LIST, FN_LIST, FUNC_SET_TABLE
    from decomp.mods.lib.menu.xpp.tests.test_nested_pages import select_row

    camera = iq_camera
    iq = open_image_list(camera)
    assert label_rows(camera, iq)[1] == 'ASPECT RATIO'
    half_press_to_rec(camera)
    button_settings(camera)
    select_row(camera, BUTTON_LIST, 1)
    press_once(camera, 'RIGHT')
    assert camera.word(NODE) == FN_LIST
    press_once(camera, 'RIGHT')
    assert camera.word(NODE) == FUNC_SET_TABLE
    index, key, icon = fn_rows(camera)['ASPECT RATIO']
    assert icon >> 24 == 0xff and icon != 0xff000637
    select_assignment(camera, FUNC_SET_TABLE, index)
    selected_glyph(camera, FUNC_SET_TABLE, 'fn-aspect-ratio')
    press_once(camera, 'EXE_M')
    assert camera.word(NODE) == FN_LIST
    assert camera.word(camera.symbols['xpp_menu_assign_last']) == 0x1cc << 16 | key


JPEG_SIZES = {
    (17, 6): ((6000, 2120), (4240, 1496), (3008, 1064)),
    (65, 24): ((6000, 2216), (4240, 1568), (3008, 1112)),
    (47, 20): ((6000, 2552), (4240, 1808), (3008, 1280)),
    (16, 9): ((6000, 3376), (4240, 2384), (3008, 1688)),
    (3, 2): ((6000, 4000), (4240, 2824), (3008, 2000)),
    (4, 3): ((5328, 4000), (3776, 2832), (2672, 2000)),
    (5, 4): ((5008, 4000), (3536, 2832), (2496, 2000)),
    (7, 6): ((4672, 4000), (3312, 2832), (2336, 2000)),
    (1, 1): ((4000, 4000), (2832, 2832), (2000, 2000)),
}
NATIVE_STOCK_ROWS = {(16, 9): 1, (1, 1): 2}


def jpeg_scan(jpeg):
    """Return the primary scan, excluding Exif, thumbnail and preview data."""
    assert jpeg[:2] == b'\xff\xd8'
    offset = 2
    while offset < len(jpeg):
        assert jpeg[offset] == 0xff
        if jpeg[offset + 1] == 0xda:
            return jpeg[offset:]
        offset += 2 + int.from_bytes(jpeg[offset + 2:offset + 4], 'big')
    raise AssertionError('JPEG has no scan')


def stock_jpeg_scans(facts):
    from hashlib import sha256
    from io import BytesIO

    from PIL import Image
    from tools import verify_sd_boot_v1_xpp_emulator as verify
    from tools.sd_boot.xpp_audit_run import stock_card
    from decomp.mods.lib.menu.xpp.tests.xt20_camera import Camera

    board, options, result = verify.ready_board('xt20-211', stock_card('xt20-211').ffboot, 600_000_000)
    assert result['failure'] is None and result['rec_reached_at'] is not None, result
    try:
        stock = Camera(board, facts, options['xpp_adc']['samples'])
        stock.run(400_000_000)
        scans = {}
        for ratio, stock_row in NATIVE_STOCK_ROWS.items():
            for size, dimensions in enumerate(JPEG_SIZES[ratio]):
                parent = open_image_list(stock)
                choose(stock, parent, 0, 3 * size + stock_row)
                half_press_to_rec(stock)
                jpeg = stock.shoot()
                with Image.open(BytesIO(jpeg)) as picture:
                    assert picture.size == dimensions
                scans[ratio, size] = sha256(jpeg_scan(jpeg)).hexdigest()
        return scans
    finally:
        board.close()


@pytest.mark.parametrize('iq_camera', ['small'], indirect=True)
@pytest.mark.timeout(1500, method='thread')
def test_native_jpeg_dimensions_for_each_size_and_ratio(iq_camera):
    from hashlib import sha256
    from io import BytesIO

    from PIL import Image

    camera = iq_camera
    crop_count = camera.symbols['xt20_capture_crops']
    scans = {}
    # Keep the original sequence through the native JPEG parity shots.
    # Chooser order can change independently of that capture sequence.
    native_first = ((3, 2), *NATIVE_STOCK_ROWS)
    added_ratios = (ratio for ratio in RATIOS if ratio not in native_first)
    for ratio in (*native_first, *added_ratios):
        index = RATIOS.index(ratio)
        sizes = JPEG_SIZES[ratio]
        for size, dimensions in enumerate(sizes):
            image = open_image_list(camera)
            choose(camera, image, 1, index)
            choose(camera, image, 0, size)
            half_press_to_rec(camera)
            count = camera.word(crop_count)
            jpeg = camera.shoot()
            with Image.open(BytesIO(jpeg)) as picture:
                assert picture.size == dimensions, (ASPECTS[index], size)
                exif = picture.getexif().get_ifd(0x8769)
                assert (exif[0xa002], exif[0xa003]) == dimensions
            assert camera.word(crop_count) == count + (ratio not in NATIVE_STOCK_ROWS and (ratio != (3, 2) or size == 1))
            if ratio in NATIVE_STOCK_ROWS:
                scans[ratio, size] = sha256(jpeg_scan(jpeg)).hexdigest()
            print(f'{ASPECTS[index]} {"LMS"[size]} {dimensions}', flush=True)
    assert camera.word(camera.symbols['xpp_menu_status']) == 0
    assert scans == stock_jpeg_scans(camera.facts)


@pytest.mark.parametrize('iq_camera, native', [
    (('small', {'FUJIMOD/SETTINGS.JSN': b'{"screen":{"aspect_ratio":{"width":16,"height":9}}}'}), 2),
    (('small', {'FUJIMOD/SETTINGS.JSN': b'{"screen":{"aspect_ratio":{"width":1,"height":1}}}'}), 3),
], indirect=['iq_camera'], ids=['legacy-16-9', 'legacy-square'])
@pytest.mark.timeout(480, method='thread')
def test_cardless_stock_boot_reads_native_image_size(iq_camera, native):
    from emulator.boards.boot_profile import resolve_boot
    from emulator.boards.browser_media import _layout
    from fujimod._native.emulator import settings_profile
    from fujimod.emulator.board import make_board
    from tools.emulator.prepare.xpp import graph_definition
    from tools.verify_sd_boot_v1_xpp_emulator import SETTINGS
    from decomp.mods.lib.menu.xpp.tests.test_nested_pages import close_menu
    from decomp.mods.lib.menu.xpp.tests.xt20_camera import Camera

    camera = iq_camera
    assert stock_size(camera) == (0, native)
    parent = open_image_list(camera)
    choose(camera, parent, 0, 2)
    close_menu(camera)
    saved = saved_size(camera)
    assert saved == (2, native)

    # Transfer the two bytes actually written by the native setter into the
    # prepared stock NOR settings record. The canonical block starts at bank
    # offset 0x10 and record offset 0x104. The profile builder seals the record.
    # The graph has no runtime electrical input for the sub-CPU power switch.
    profile = resolve_boot('xt20-211')
    layout = _layout('xt20-211')
    layout['settings']['image_size'] = {
        'store': 'main', 'offset': 0x11b - 0x10 + 0x104,
        'values': {'saved': list(saved)},
    }
    _, records = settings_profile(json.dumps(layout), profile.flash_storage,
                                  {**SETTINGS, 'image_size': 'saved'})
    definition, assets, options = graph_definition(profile, storage_profile='profile', camera_settings=SETTINGS)
    flash = bytearray(assets['flash'])
    for block, record in records:
        start = block << 16
        flash[start:start + len(record)] = record
    assets['flash'] = bytes(flash)
    stock = make_board(definition, assets)
    try:
        stock.set_execution_policy('exact')
        stock.native.card_insert('sd', camera.board.native.card_medium('sd'), False, False)
        stock_camera = Camera(stock, camera.facts, options['xpp_adc']['samples'])
        for _ in range(60):
            stock_camera.run(10_000_000)
            if stock_camera.word(0x11cf044) & 0xff == 3:
                break
        assert stock_camera.word(0x11cf044) & 0xff == 3
        assert not json.loads(stock.native.card_state('sd'))['present']
        assert stock_size(stock_camera) == saved_size(stock_camera) == saved
        assert len(rows(stock_camera, IMAGE_SIZE)) == 9
    finally:
        stock.close()
