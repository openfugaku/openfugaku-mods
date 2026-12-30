"""One cold X-T3 (xt3-511) boot with the four film-effect mods and Focalized UI, and the native-input walk the menu
tests of light-leaks, film-borders and date-stamp share.

The boot is built once per pytest process (`film_effects_camera`): a production SD card with fujimod, the four mods and
focalized-ui, booted on the strict XP4 board. Every test drives Focal through the ADC-ladder keys of the walkthrough
runner (MENU/OK opens or applies, UP/DOWN move, BACK leaves), and ends with the page closed so the next walk starts from
REC. The page helpers are Focalized UI's own (decomp/mods/focalized-ui/tests: test_xt3_root_native,
xt3_mod_rows_support); the I.Q. tab is tab 0.
"""
from pathlib import Path
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[6]
FOCAL_TESTS = ROOT / 'decomp/mods/focalized-ui/tests'

from decomp.mods.focalized_ui.tests.test_xt3_root_native import (OUT, choose_label, close_page, menu_state, open_page, root_probe,  # noqa: E402
                                                                 shot, without_glyph)
from decomp.mods.focalized_ui.tests.xt3_mod_rows_support import enter_group, goto_label, mod_int, row_index  # noqa: E402

MODS = ['fujimod', 'halation', 'light-leaks', 'film-borders', 'date-stamp', 'focalized-ui']
IMAGE_QUALITY_TAB = 0
CPU_SECONDS = 3600

_camera = None


def film_effects_camera():
    """The booted camera, built on first use and shared by every test of the process."""
    global _camera
    if _camera is None:
        from emulator.viewer.camera_catalog import CameraCatalog
        from emulator.viewer.xt3_511.card import CardBuild
        from tools.sd_boot import xp4_mods
        OUT.mkdir(parents=True, exist_ok=True)
        work = tempfile.mkdtemp(prefix='xt3-film-effects-', dir=OUT)
        mods, card = Path(work) / 'mods', Path(work) / 'card'
        xp4_mods.request_build('xt3-511', MODS, mods)
        xp4_mods.compose_sd_card('xt3-511', mods, card, packing='packed', variant='production', sd_card_read='rom')
        catalog = CameraCatalog.load('xt3-511')
        inventory = CardBuild.load(card, mods, firmware_id=catalog.data['firmware_id'],
                                   firmware_sha256=catalog.data['firmware_sha256'])
        _camera = catalog.implementation('camera')(inventory, Path(work) / 'run', catalog=catalog)
        _camera.mods_elf = mods / 'mods.elf'
    return _camera


def choose_row_value(camera, pages, row, value, name):
    """I.Q. > pages... > row > value, through native input, and the page closed again.

    Opens Focal's page on the I.Q. tab, drills into each page of `pages` (labels, outermost first), opens `row`'s
    picker, moves to `value`, applies it with MENU/OK, and checks the apply counted once without refusal and the
    row now shows `value`."""
    assert root_probe(camera)['registered'] == 1 and root_probe(camera)['error'] == 0
    open_page(camera)
    assert menu_state(camera)['tab'] == IMAGE_QUALITY_TAB
    try:
        for page in pages:
            enter_group(camera, page)
        state = goto_label(camera, row)
        shot(camera, f'{name}_row.png')
        camera.press('menu_ok', until=lambda: menu_state(camera)['picker'] == 1, description=f'the picker of {row}')
        state = choose_label(camera, value)
        count = state['apply_count']
        camera.press('menu_ok', until=lambda: menu_state(camera)['picker'] == 0, description=f'{value} to apply')
        state = menu_state(camera)
        assert state['apply_count'] == count + 1 and state['apply_refused'] == 0, state
        assert without_glyph(state['values'][row_index(state)]) == value, state['values']
        shot(camera, f'{name}_applied.png')
    finally:
        close_page(camera)
