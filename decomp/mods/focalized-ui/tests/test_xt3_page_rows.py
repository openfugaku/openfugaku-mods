"""X-T3 5.11 emulator coverage for the mod rows that open a page or run an action in Focalized UI's
menu (T11d): RECIPES on the I.Q. tab and FORMAT CARD NAME in SET UP > SAVE DATA SET-UP.

One cold boot of a production SD card with recipes, recipe-exif and sd-volume-name.
"""
import struct
import tempfile
from pathlib import Path

import pytest

from decomp.mods.focalized_ui.tests.xt3_mod_rows_support import ROOT, focused_label, change_and_restore, row_index, enter_group, goto_label, leave_group, picker_labels, rail_to
from decomp.mods.focalized_ui.tests.test_xt3_root_native import OUT, REDRAW_QUIET, menu_state, open_page, root_probe, shot, without_glyph

SET_UP = 5
MODS = ['fujimod', 'recipes', 'recipe-exif', 'decomp/mods/sd-volume-name/xp4', 'focalized-ui']

pytestmark = [pytest.mark.slow, pytest.mark.focalized_ui_cpu_seconds(3600),
              pytest.mark.timeout(3600)]


@pytest.fixture(scope='module')
def camera():
    from emulator.viewer.camera_catalog import CameraCatalog
    from emulator.viewer.xt3_511.card import CardBuild
    from tools.sd_boot import xp4_mods
    OUT.mkdir(parents=True, exist_ok=True)
    work = tempfile.mkdtemp(prefix='xt3-page-rows-', dir=OUT)
    mods, card = Path(work) / 'mods', Path(work) / 'card'
    xp4_mods.request_build('xt3-511', [str(ROOT / m) if '/' in m else m for m in MODS], mods)
    xp4_mods.compose_sd_card('xt3-511', mods, card, packing='packed', variant='production', sd_card_read='rom')
    catalog = CameraCatalog.load('xt3-511')
    inventory = CardBuild.load(card, mods, firmware_id=catalog.data['firmware_id'],
                               firmware_sha256=catalog.data['firmware_sha256'])
    recipes = ROOT / 'decomp/mods/recipes/optional/preloaded/FUJIMOD/RECIPES'
    card_files = {f'FUJIMOD/RECIPES/{name}': (recipes / name).read_bytes()
                  for name in sorted(path.name for path in recipes.glob('*.JSN'))}
    camera = catalog.implementation('camera')(inventory, Path(work) / 'run', catalog=catalog,
                                              card_files=card_files)
    camera.mods_elf = mods / 'mods.elf'
    return camera


def open_and_back(camera, label, more_than_none=False):
    """OK on the focused row `label` opens its picker, BACK returns to the list."""
    state = goto_label(camera, label)
    depth = state['depth']
    camera.press('menu_ok', until=lambda: menu_state(camera)['picker'] == 1,
                 description=f'the picker of {label}')
    state = menu_state(camera)
    assert state['choices'] >= 1 and state['apply_refused'] == 0, (label, state)
    if more_than_none:
        assert len(picker_labels(state)) > 1, (label, picker_labels(state), state)
    camera.press('back', until=lambda: menu_state(camera)['picker'] == 0,
                 description=f'{label} to close')
    state = menu_state(camera)
    assert state['depth'] == depth and state['apply_refused'] == 0, (label, state)


def thumb_extent(camera):
    """The first and last y of the scroll thumb in the right-edge column below the title."""
    # The popup's gray 163 highlight runs under the thumb's column; the thumb over it is lighter.
    ys = [48 + i for i, (r, g, b) in enumerate(camera.pixels((712, 48, 713, 480)))
          if r >= 120 and abs(r - g) < 4 and abs(g - b) < 4 and (r, g, b) != (163, 163, 163)]
    return (ys[0], ys[-1]) if ys else None


def recipes_thumb(camera):
    """In the RECIPES picker the thumb reaches the bottom of the rows only on the last listed choice."""
    goto_label(camera, 'RECIPES')
    camera.press('menu_ok', until=lambda: menu_state(camera)['picker'] == 1, description='RECIPES')
    state = menu_state(camera)
    count, bottoms = state['choices'], {}
    assert count > 3, state
    middle = count // 2
    for index in range(state['choice'], count - 1):
        camera.press('down', until=lambda index=index: menu_state(camera)['choice'] > index,
                     description='the next recipe')
        state = menu_state(camera)
        assert 0 <= state['choice'] - state['picker_top'] < len(picker_labels(state)), state
        if state['choice'] in (middle, count - 1):
            camera.settle(REDRAW_QUIET)
            extent = thumb_extent(camera)
            assert extent, state
            bottoms[state['choice']] = extent[1]
            shot(camera, f"recipes_picker_{'last' if state['choice'] == count - 1 else 'mid'}.png")
    assert bottoms[count - 1] > bottoms[middle] + 20, bottoms
    # The track is the popup's 8 slots (y34..417).
    assert bottoms[count - 1] >= 410, bottoms
    camera.press('back', until=lambda: menu_state(camera)['picker'] == 0, description='RECIPES to close')


def recipes_paging(camera):
    """NEXT and PREV turn the page and keep the picker open, with the focus on the page's first recipe."""
    goto_label(camera, 'RECIPES')
    camera.press('menu_ok', until=lambda: menu_state(camera)['picker'] == 1, description='RECIPES')
    camera.press('up', until=lambda: focused_label(menu_state(camera)) == 'NEXT >', description='NEXT')
    camera.press('menu_ok', until=lambda: picker_labels(menu_state(camera))[0] == '< PREV',
                 description='the second page')
    state = menu_state(camera)
    assert state['picker'] == 1 and state['choice'] == 1 and state['picker_top'] == 0, state
    assert focused_label(state) not in ('< PREV', 'NEXT >'), picker_labels(state)
    camera.press('up', until=lambda: focused_label(menu_state(camera)) == '< PREV', description='PREV')
    camera.press('menu_ok', until=lambda: picker_labels(menu_state(camera))[0] != '< PREV',
                 description='the first page')
    state = menu_state(camera)
    assert state['picker'] == 1 and state['choice'] == 0, state
    camera.press('back', until=lambda: menu_state(camera)['picker'] == 0, description='RECIPES to close')


def apply_first_recipe(camera):
    """Pick the first recipe of the RECIPES list; the row then shows its name."""
    state = goto_label(camera, 'RECIPES')
    camera.press('menu_ok', until=lambda: menu_state(camera)['picker'] == 1, description='RECIPES')
    state = menu_state(camera)
    name = focused_label(state)
    assert name and name not in ('NONE', '---'), picker_labels(state)
    camera.press('menu_ok', until=lambda: menu_state(camera)['picker'] == 0,
                 description=f'{name} to apply')
    state = menu_state(camera)
    assert state['apply_refused'] == 0, state
    camera.wait_until(lambda: without_glyph(menu_state(camera)['values'][row_index(menu_state(camera))])
                      == name, f'the applied recipe {name}')


def test_xt3_page_rows(camera):
    assert root_probe(camera)['registered'] == 1 and root_probe(camera)['error'] == 0
    open_page(camera)
    open_and_back(camera, 'RECIPES', more_than_none=True)
    recipes_thumb(camera)
    recipes_paging(camera)
    apply_first_recipe(camera)
    rail_to(camera, SET_UP)
    enter_group(camera, 'SAVE DATA SET-UP')
    change_and_restore(camera, 'FORMAT CARD NAME',
                       lambda: struct.unpack('<i', camera.read(camera.mod_address(
                           'save_data_date_card_name'), 4))[0])
    leave_group(camera)
