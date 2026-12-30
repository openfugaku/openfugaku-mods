"""Native controls and capture on an explicitly supplied combined resident card.

XPP_RESIDENT_BUNDLE names a directory containing build/manifest.json and
card/ffboot.bin. The input is never modified; outputs belong to pytest's temp tree.
The key helper's declared sub-CPU polling writes are the same as the port's other tests.
"""
from io import BytesIO
import hashlib
import json
import os
from pathlib import Path
import sys

from PIL import Image
import pytest

from tools import firmware_registry as registry
from decomp.mods.lib.menu.xpp.tests.xt20_camera import Camera, FIRMWARE, PRESET_RATIOS, boot_seeded
from decomp.mods.lib.menu.xpp.tests.xt20_menu import NODE, cursor, leave_menu, step, tap
from decomp.mods.lib.menu.xpp.tests.test_setup_list import TAB_BAR, go_to
from tools import stock_facts


@pytest.mark.timeout(1800, method='thread')
def test_shared_aspect_surround_guides_and_jpeg_on_combined_card(tmp_path):
    selected = os.environ.get('XPP_RESIDENT_BUNDLE')
    if not selected:
        pytest.skip('set XPP_RESIDENT_BUNDLE to the combined resident build to exercise')
    bundle = Path(selected)
    manifest = json.loads((bundle / 'build/manifest.json').read_text())
    boot = (bundle / 'card/ffboot.bin').read_bytes()
    original = hashlib.sha256(boot).hexdigest()
    symbols = {name: int(value, 16) for name, value in manifest['symbols'].items()}
    assert {'shape_aspect_item', 'shape_surround_item', 'shape_guideline_item',
            'shape_settings', 'xt20_capture_crops'} <= symbols.keys()
    assert 'xt20_screen_settings' not in symbols  # one shared screen settings section
    board, options = boot_seeded(boot, {})
    facts = json.loads(stock_facts.firmware_file(registry.load(FIRMWARE), 'facts.json').read_text())['facts']
    cam = Camera(board, facts, options['xpp_adc']['samples'])
    cam.symbols, cam.root = symbols, tmp_path
    ratio = lambda: cam.word(symbols['shape_aspect_ratio'])
    try:
        cam.run(400_000_000)
        assert cam.word(symbols['xpp_menu_status']) == 0
        assert ratio() == 3 | (2 << 16)
        cam.save(tmp_path / 'combined-rec.png')
        step(cam, 'EXE_M')
        step(cam, 'LEFT')
        go_to(cam, TAB_BAR, 0)
        step(cam, 'RIGHT')
        image_list = cam.word(NODE)
        go_to(cam, image_list, 1)
        step(cam, 'RIGHT')
        assert cam.word(NODE + 0x10) == len(PRESET_RATIOS) and cursor(cam) == 0
        picker = cam.word(NODE)
        go_to(cam, picker, PRESET_RATIOS.index((4, 3)))
        assert ratio() == 4 | (3 << 16)
        tap(cam, 'DISP_B')
        assert ratio() == 3 | (2 << 16)
        step(cam, 'RIGHT')
        for row, selected in enumerate(PRESET_RATIOS):
            go_to(cam, cam.word(NODE), row)
            assert cam.aspect_preset_index() == row, selected
        go_to(cam, cam.word(NODE), PRESET_RATIOS.index((5, 4)))
        assert ratio() == 5 | (4 << 16)
        cam.run(300_000_000)
        cam.save(tmp_path / 'combined-aspect-5-4.png')
        tap(cam, 'EXE_M')
        leave_menu(cam)
        cam.run(300_000_000)
        assert ratio() == 5 | (4 << 16)
        cropped = cam.shoot()
        with Image.open(BytesIO(cropped)) as picture:
            assert picture.size == (5008, 4000)
            dimensions = picture.getexif().get_ifd(0x8769)
            assert (dimensions[0xa002], dimensions[0xa003]) == picture.size
        (tmp_path / 'combined-5-4.jpg').write_bytes(cropped)
        saved = json.loads(bytes(board.native.card_read('sd', 'FUJIMOD/SETTINGS.JSN')))
        assert saved['screen']['aspect_ratio'] == {'width': 5, 'height': 4}
        assert cam.word(symbols['xt20_capture_crops']) >= 1
        assert cam.word(symbols['xpp_menu_status']) == 0
    finally:
        board.close()
    assert hashlib.sha256((bundle / 'card/ffboot.bin').read_bytes()).hexdigest() == original
