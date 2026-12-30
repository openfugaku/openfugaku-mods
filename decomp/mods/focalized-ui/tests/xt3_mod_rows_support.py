"""Shared boot and navigation for the X-T3 5.11 mod rows tests (test_xt3_mod_rows_image_quality,
test_xt3_mod_rows_noise_and_setup).

One cold boot of a production SD card with Focalized UI and the mods that put rows in the stock
menu tables. The page helpers are test_xt3_root_native's. Pickers apply through the mod's own
handler (lib/menu xpp_menu_property_choose), never the stock setparam path.
"""
import re
import struct
import tempfile
from pathlib import Path

import pytest

from decomp.mods.focalized_ui.tests.test_xt3_root_native import OUT, REDRAW_QUIET, menu_state, shot, thumb_pixels, without_glyph

ROOT = Path(__file__).resolve().parents[4]
SET_UP = 5
MODS = ['fujimod', 'clarity', 'color-chrome', 'aspect-ratio',
        'framing-guideline', 'decomp/mods/date-folders/xp4',
        'decomp/mods/sd-volume-name/xp4', 'noise-reduction', 'hide-films', 'focalized-ui']
FOCALIZED_UI = 'FOCALIZED UI'
CPU_SECONDS = 3600


@pytest.fixture(scope='module')
def camera():
    from emulator.viewer.camera_catalog import CameraCatalog
    from emulator.viewer.xt3_511.card import CardBuild
    from tools.sd_boot import xp4_mods
    OUT.mkdir(parents=True, exist_ok=True)
    work = tempfile.mkdtemp(prefix='xt3-mod-rows-', dir=OUT)
    mods, card = Path(work) / 'mods', Path(work) / 'card'
    xp4_mods.request_build('xt3-511', [str(ROOT / m) if '/' in m else m for m in MODS], mods)
    xp4_mods.compose_sd_card('xt3-511', mods, card, packing='packed', variant='production', sd_card_read='rom')
    catalog = CameraCatalog.load('xt3-511')
    inventory = CardBuild.load(card, mods, firmware_id=catalog.data['firmware_id'],
                               firmware_sha256=catalog.data['firmware_sha256'])
    camera = catalog.implementation('camera')(inventory, Path(work) / 'run', catalog=catalog)
    camera.mods_elf = mods / 'mods.elf'
    return camera


def mod_int(camera, name):
    """A mod variable as a signed 32-bit integer."""
    return struct.unpack('<i', camera.read(camera.mod_address(name), 4))[0]


def local_symbol(camera, name):
    """The address of a file-local symbol of the mods' link."""
    from elftools.elf.elffile import ELFFile
    with open(camera.mods_elf, 'rb') as handle:
        table = ELFFile(handle).get_section_by_name('.symtab')
        for symbol in table.iter_symbols():
            if symbol.name == name:
                return symbol['st_value']
    raise KeyError(name)


def row_index(state):
    return state['row'] - state['top']


def goto_label(camera, label):
    """Move the focus to the row captioned `label` of the list the page shows: toward it when it
    is in the window, else DOWN."""
    for _ in range(menu_state(camera)['rows'] + 1):
        state = menu_state(camera)
        names = [without_glyph(name) for name in state['labels']]
        if names[row_index(state)] == label:
            return state
        wanted = state['top'] + names.index(label) if label in names else state['row'] + 1
        camera.press('up' if wanted < state['row'] else 'down',
                     until=lambda before=state['row']: menu_state(camera)['row'] != before,
                     description=f'the row {label}')
    raise AssertionError(f'no row {label}')


def rail_to(camera, tab):
    camera.press('left', until=lambda: menu_state(camera)['rail'] == 1, description='the rail focus')
    while menu_state(camera)['tab'] != tab:
        before = menu_state(camera)['tab']
        camera.press('down', until=lambda before=before: menu_state(camera)['tab'] != before,
                     description='the next tab')
    camera.press('right', until=lambda: menu_state(camera)['rail'] == 0, description='the row focus')


def picker_labels(state):
    return [without_glyph(name) for name in state['picker_labels'][:state['choices']] if name]


def focused_label(state):
    """The label of the focused choice: the window starts at picker_top, not at the choice."""
    return without_glyph(state['picker_labels'][state['choice'] - state['picker_top']])


def check_window(camera, state, label, thumb=False):
    """A picker of at most 3 choices lists them all from the first and draws no scroll thumb; the
    window always holds the focused choice."""
    shown = len(picker_labels(state))
    assert shown >= 1 and 0 <= state['choice'] - state['picker_top'] < shown, (label, state)
    if state['choices'] <= 3:
        assert shown == state['choices'] and state['picker_top'] == 0, (label, state)
        if thumb:  # one redraw wait (a full quiet interval) per run: the test is CPU-budgeted
            camera.settle(REDRAW_QUIET)
            assert thumb_pixels(camera) == 0, (label, 'thumb with every choice visible')


def change_and_restore(camera, label, read_state):
    """Open the picker of the focused row `label`, apply the next value, check the mod's state
    through `read_state` and the row, then restore the first value."""
    state = goto_label(camera, label)
    first_value = without_glyph(state['values'][row_index(state)])
    first = read_state()
    camera.press('menu_ok', until=lambda: menu_state(camera)['picker'] == 1,
                 description=f'the picker of {label}')
    state = menu_state(camera)
    assert state['choices'] >= 2, state
    check_window(camera, state, label, thumb=label == 'SURROUND VIEW')
    original = state['choice']
    camera.press('down', until=lambda: menu_state(camera)['choice'] != original,
                 description='the next value')
    target = focused_label(menu_state(camera))
    assert target != first_value, (label, target, first_value)
    count = menu_state(camera)['apply_count']
    camera.press('menu_ok', until=lambda: menu_state(camera)['picker'] == 0,
                 description=f'{target} to apply')
    state = menu_state(camera)
    assert state['apply_count'] == count + 1 and state['apply_refused'] == 0, (label, state)
    assert without_glyph(state['values'][row_index(state)]) == target, (label, state['values'])
    changed = read_state()
    assert changed != first, (label, first, changed)
    shot(camera, 'mod_row_' + re.sub(r'[^a-z0-9]+', '_', label.lower()) + '.png')
    # Back to the first value.
    camera.press('menu_ok', until=lambda: menu_state(camera)['picker'] == 1,
                 description='the picker again')
    check_window(camera, menu_state(camera), label)
    camera.press('up', until=lambda: menu_state(camera)['choice'] == original,
                 description='the first value')
    camera.press('menu_ok', until=lambda: menu_state(camera)['picker'] == 0,
                 description='the first value to apply')
    state = menu_state(camera)
    assert without_glyph(state['values'][row_index(state)]) == first_value, (label, state['values'])
    assert read_state() == first, (label, first, read_state())
    return first, changed


def enter_group(camera, label):
    goto_label(camera, label)
    depth = menu_state(camera)['depth']
    camera.press('menu_ok', until=lambda: menu_state(camera)['depth'] == depth + 1,
                 description=f'the group {label}')


def leave_group(camera):
    depth = menu_state(camera)['depth']
    camera.press('back', until=lambda: menu_state(camera)['depth'] == depth - 1,
                 description='the list above')


def signed(camera, address):
    """A reader of the signed 32-bit variable at `address`."""
    return lambda: struct.unpack('<i', camera.read(address, 4))[0]
