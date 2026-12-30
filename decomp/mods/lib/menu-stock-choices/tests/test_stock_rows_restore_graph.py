"""lib/menu-stock-choices on the graph board: the card file and the restore at start
(../README.md). Runs after test_stock_rows_graph.py on the same boot (fixture `stock_camera`,
conftest.py):

1. ULTRAFINE committed in the I.Q. popup is saved to FUJIMOD/SETTINGS.JSN, section
   "stock_choices", under the X70 names: setting "image_quality", value "ultra_fine";
2. a second boot of the same card with that file restores it: the test mod's value is
   ULTRAFINE again, one choice restored, and the bank keeps the stock FINE it booted with
   (the restore writes no stock setting);
3. a boot whose file names a value that is not a value of the choice keeps the whole section
   unapplied (decode refuses it) and the mod value stays unset.
"""
import json

import pytest

from decomp.mods.lib.menu.xpp.tests.xt20_camera import Camera, FIRMWARE, available, boot_seeded
from decomp.mods.lib.menu.xpp.tests.xt20_menu import NODE, cursor, leave_menu, step, tap
from decomp.mods.lib.menu.xpp.tests.test_setup_list import TAB_BAR, go_to

from tools import firmware_registry as registry
from tools import stock_facts

pytestmark = pytest.mark.skipif(available() is not None, reason='needs xt20-211 and Arm GNU 13.2.Rel1')

SETTINGS = 'FUJIMOD/SETTINGS.JSN'
BANK, QUALITY_BYTE = 0x114c36c, 0x11d
FINE, ULTRA = 0, 6
IMAGE_TAB, IMAGE_LIST, QUALITY_ROW, RECMENU_QUALITY = 0, 0xea38e4, 1, 0xec1c60


def word(camera, name, index=0):
    return camera.word(camera.symbols[name] + 4 * index)


def stored(camera):
    return bytes(camera.board.read_physical(BANK + QUALITY_BYTE, 1))[0]


def card_file(camera, path):
    from fujimod._native.emulator import NativeError
    try:
        return bytes(camera.board.native.card_read('sd', path))
    except NativeError:
        return None


def stock_choice_values(document):
    """{setting: value} of the stock_choices section."""
    section = json.loads(document)['stock_choices']
    return {item['setting']: item.get('value', '') for item in section.get('current', {}).get('values', [])}


def reboot(camera, files):
    board, options = boot_seeded((camera.root / 'card/ffboot.bin').read_bytes(), files)
    facts = json.loads(stock_facts.firmware_file(registry.load(FIRMWARE), 'facts.json').read_text())['facts']
    cam = Camera(board, facts, options['xpp_adc']['samples'])
    cam.root, cam.symbols = camera.root, camera.symbols
    cam.run(600_000_000)          # past the 300-tick settings start
    return cam


def choose(camera, row):
    leave_menu(camera)
    step(camera, 'EXE_M')
    step(camera, 'LEFT')
    go_to(camera, TAB_BAR, IMAGE_TAB)
    step(camera, 'RIGHT')
    go_to(camera, IMAGE_LIST, QUALITY_ROW)
    step(camera, 'RIGHT')
    assert camera.word(NODE) == RECMENU_QUALITY
    rows = camera.word(NODE + 0x10)
    for _ in range(2 * rows):                  # DOWN wraps; a tap can be lost while drawing
        if cursor(camera) == row:
            break
        tap(camera, 'DOWN')
    assert cursor(camera) == row, (cursor(camera), rows)
    tap(camera, 'EXE_M')
    camera.run(100_000_000)
    leave_menu(camera)


def test_graph_committed_choice_is_saved_to_the_card(stock_camera):
    camera = stock_camera
    choose(camera, FINE)              # a change on each commit, whatever the earlier tests left
    assert word(camera, 'stock_test_enabled') == 0 and stored(camera) == FINE
    choose(camera, 5)
    assert (word(camera, 'stock_test_enabled'), word(camera, 'stock_test_value')) == (1, ULTRA)
    document = None
    for _ in range(40):
        camera.run(50_000_000)
        document = card_file(camera, SETTINGS)
        if document and stock_choice_values(document).get('image_quality') == 'ultra_fine':
            break
    assert document is not None, 'no FUJIMOD/SETTINGS.JSN on the card'
    (camera.root / 'saved-settings.json').write_bytes(document)
    assert stock_choice_values(document) == {'image_quality': 'ultra_fine'}
    camera.saved_settings = document


def test_graph_saved_choice_is_restored_at_start(stock_camera):
    document = getattr(stock_camera, 'saved_settings', None)
    if document is None:
        pytest.skip('no saved card file from the previous test')
    camera = reboot(stock_camera, {SETTINGS: document})
    try:
        assert word(camera, 'stock_test_status') == 0
        assert word(camera, 'x70_stock_choices_restored') == 1
        assert (word(camera, 'stock_test_enabled'), word(camera, 'stock_test_value')) == (1, ULTRA)
        assert stored(camera) == FINE
        assert word(camera, 'xpp_menu_stock_status') == 0
    finally:
        camera.board.close()


def test_graph_unknown_value_is_not_applied(stock_camera):
    bad = json.dumps({'stock_choices': {'current': {'values': [
        {'setting': 'image_quality', 'value': 'ultra_coarse'}]}}}).encode()
    camera = reboot(stock_camera, {SETTINGS: bad})
    try:
        assert word(camera, 'x70_stock_choices_restored') == 0
        assert word(camera, 'stock_test_enabled') == 0
        assert stored(camera) == FINE
    finally:
        camera.board.close()
