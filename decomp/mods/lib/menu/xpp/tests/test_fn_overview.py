"""Native X-T20 assignment artwork and retained Fn action owners."""
import json
from contextlib import contextmanager

from PIL import Image
import pytest

from decomp.tools import mod_ninja_xpp
from decomp.mods.lib.menu.xpp.tests.test_assignment_artwork import button_settings, fn_rows, select_assignment, selected_glyph
from decomp.mods.lib.menu.xpp.tests.xt20_menu import BUTTON_LIST, FN_LIST, FUNC_SET_TABLE, NODE, stored_func
from decomp.mods.lib.menu.xpp.tests.test_iq_pages import press_once, rows
from decomp.mods.lib.menu.xpp.tests.test_menu_rendering import capture
from decomp.mods.lib.menu.xpp.tests.test_nested_pages import close_menu, select_row
from decomp.mods.lib.menu.xpp.tests.xt20_menu import QUICK_GRID, QUICK_LIST
from decomp.mods.lib.menu.xpp.tests.xt20_menu import document, wait
from decomp.mods.lib.menu.xpp.tests.test_stock_feel_quick import assignment_labels
from tools import firmware_registry as registry
from tools.sd_boot import xpp_availability, xpp_mods
from decomp.mods.lib.menu.xpp.tests.xt20_camera import Camera, FIRMWARE, MOD_FUNCTION_KEY, available, boot_seeded
from tools import stock_facts

REQUEST = mod_ninja_xpp.Request(
    tuple(xpp_availability.build_directory(name, FIRMWARE)
          for name in ('aspect-ratio', 'raw-view', 'snap-focus')),
    target=FIRMWARE, region='located-0',
)


@contextmanager
def camera_at_rec(boot, root, symbols, medium=None):
    board, options = boot_seeded(boot, {}, card_medium=medium)
    try:
        facts = json.loads(stock_facts.firmware_file(registry.load(FIRMWARE), 'facts.json').read_text())['facts']
        camera = Camera(board, facts, options['xpp_adc']['samples'])
        camera.root = root
        camera.symbols = symbols
        capacity = xpp_mods.load_target(FIRMWARE)['menu_layout']['capacity']
        camera.label_count = capacity['entries'] + capacity['value_pool'] + 2 * capacity['pages']
        camera.run(400_000_000)
        yield camera
    finally:
        board.close()


def open_overview(camera):
    button_settings(camera)
    select_row(camera, BUTTON_LIST, 1)
    press_once(camera, 'RIGHT')
    assert camera.word(NODE) == FN_LIST


def open_fn_chooser(camera, slot):
    select_row(camera, FN_LIST, slot)
    press_once(camera, 'RIGHT')
    assert camera.word(NODE) == FUNC_SET_TABLE


def confirm_fn(camera, slot, key):
    press_once(camera, 'EXE_M')
    assert camera.word(NODE) == FN_LIST
    last = camera.symbols['xpp_menu_assign_last']
    assert camera.word(last) == ((0x1cc + slot) << 16 | key)


def screenshot(camera, name):
    capture(camera, name)
    with Image.open(camera.root / (name + '.png')) as picture:
        return picture.copy()


def assignment_cell(frame, slot, top, bottom):
    y = 60 + 48 * slot
    return frame.crop((607, y + top, 699, y + bottom)).tobytes()


@pytest.mark.skipif(available() is not None, reason='needs X-T20 inputs and Arm GNU 13.2')
@pytest.mark.ninja_build(REQUEST)
@pytest.mark.timeout(950, method='thread')
@pytest.mark.slow
def test_native_fn_overview_and_quick_editor(tmp_path):
    build = mod_ninja_xpp.build(REQUEST)
    manifest = json.loads((build / 'manifest.json').read_text())
    assert all(row['available'] for row in manifest['availability']), manifest['availability']
    symbols = {name: int(value, 16) for name, value in manifest['symbols'].items()}
    boot = xpp_mods.ffboot_image(FIRMWARE, build)

    with camera_at_rec(xpp_mods.stock_image(FIRMWARE), tmp_path, {}) as stock:
        open_overview(stock)
        stock_frame = screenshot(stock, 'fn-stock')
        select_row(stock, FN_LIST, 3)
        stock_slot_selected = screenshot(stock, 'fn-stock-selected')

    assignments = ('RAW VIEW ASSIST', 'SNAP FOCUS', 'ASPECT RATIO')
    with camera_at_rec(boot, tmp_path, symbols) as camera:
        assert camera.word(symbols['xpp_menu_status']) == 0
        open_overview(camera)
        assert screenshot(camera, 'fn-before').tobytes() == stock_frame.tobytes()
        for slot, name in enumerate(assignments):
            original = stored_func(camera, slot)
            open_fn_chooser(camera, slot)
            row, key, _ = fn_rows(camera)[name]
            select_assignment(camera, FUNC_SET_TABLE, row)
            selected_glyph(camera, FUNC_SET_TABLE, f'fn-chooser-{slot}')
            confirm_fn(camera, slot, key)
            # Stock updates its preview mirror separately from the working and canonical fields.
            assert stored_func(camera, slot)[::2] == original[::2]
            assert camera.word(symbols['xpp_menu_fn_owned'] + 4 * (MOD_FUNCTION_KEY - key)) & (1 << slot)

        select_row(camera, FN_LIST, 3)
        after = screenshot(camera, 'fn-after')
        assert after.crop((0, 0, 607, 480)).tobytes() == stock_slot_selected.crop((0, 0, 607, 480)).tobytes()
        assert after.crop((0, 204, 720, 480)).tobytes() == stock_slot_selected.crop((0, 204, 720, 480)).tobytes()
        assert after.crop((710, 60, 720, 204)).tobytes() == stock_slot_selected.crop((710, 60, 720, 204)).tobytes()
        assert len({assignment_cell(after, slot, 1, 24) for slot in range(3)}) == 3
        for slot in range(3):
            assert assignment_cell(after, slot, 1, 24) != assignment_cell(stock_slot_selected, slot, 1, 24)
            # The new caption reaches below the icon and contains foreground ink.
            y = 60 + 48 * slot
            ink = sum(camera.pixel(x, py)[0] > 110 for x in range(608, 698) for py in range(y + 25, y + 46))
            assert ink > 45, (slot, ink)

        raw_caption_first = sum(camera.pixel(x, y)[0] > 110 for x in range(608, 698) for y in range(84, 94))
        assert raw_caption_first > 45, raw_caption_first  # RAW VIEW is above ASSIST.

        for slot in (3, 4):
            original = stored_func(camera, slot)
            open_fn_chooser(camera, slot)
            stock_key = rows(camera, FUNC_SET_TABLE)[0][0]
            select_assignment(camera, FUNC_SET_TABLE, 0)
            press_once(camera, 'EXE_M')
            assert camera.word(NODE) == FN_LIST
            assert stored_func(camera, slot)[0] != original[0], stock_key

        press_once(camera, 'DISP_B')
        select_row(camera, BUTTON_LIST, 0)
        press_once(camera, 'RIGHT')
        assert camera.word(NODE) == QUICK_GRID
        before = screenshot(camera, 'quick-before')
        press_once(camera, 'EXE_M')
        assert camera.word(NODE) == QUICK_LIST
        row, key = next((row, key) for row, (key, caption, _) in enumerate(assignment_labels(camera))
                        if caption == 'ASPECT RATIO')
        select_assignment(camera, QUICK_LIST, row)
        selected_glyph(camera, QUICK_LIST, 'quick-chooser')
        press_once(camera, 'EXE_M')
        assert camera.word(NODE) == QUICK_GRID
        assert camera.word(symbols['xpp_menu_assign_last']) == (0x161 << 16 | key)
        quick = screenshot(camera, 'quick-after')
        assert quick.crop((23, 50, 160, 135)).tobytes() != before.crop((23, 50, 160, 135)).tobytes()

        close_menu(camera)
        saved_actions = {'fn1': 'raw_view', 'fn2': 'snap_focus'}
        assert wait(camera, lambda: (saved := document(camera)) and saved.get('controls', {}).get('function') == saved_actions)
        medium = camera.board.native.card_medium('sd')

    with camera_at_rec(boot, tmp_path, symbols, medium=medium) as rebooted:
        assert document(rebooted)['controls']['function'] == saved_actions
        open_overview(rebooted)
        select_row(rebooted, FN_LIST, 3)
        frame = screenshot(rebooted, 'fn-after-power-cycle')
        for slot in (0, 1):
            assert assignment_cell(frame, slot, 1, 46) == assignment_cell(after, slot, 1, 46)
        # Only direct Fn action identities are persisted on the X-T20.
        assert assignment_cell(frame, 2, 1, 46) == assignment_cell(stock_slot_selected, 2, 1, 46)
        press_once(rebooted, 'DISP_B')
        select_row(rebooted, BUTTON_LIST, 0)
        press_once(rebooted, 'RIGHT')
        assert rebooted.word(NODE) == QUICK_GRID
        quick_reset = screenshot(rebooted, 'quick-after-power-cycle')
        cell = (23, 50, 160, 135)
        assert quick_reset.crop(cell).tobytes() == before.crop(cell).tobytes()
