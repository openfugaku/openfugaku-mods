"""X-T3 5.11 emulator coverage for SET UP > FUJIMOD SET-UP > MENU STYLE in the STOCK look: it is the list's only
row, its picker offers STOCK and X100VI, and choosing X100VI stores menu.style on the SD card and reopens the menu
in the X100VI look. The X100VI look itself is the x100vi_menu walkthrough's."""
import tempfile
from pathlib import Path

import pytest

from decomp.mods.focalized_ui.tests.xt3_mod_rows_support import enter_group
from decomp.mods.focalized_ui.tests.test_xt3_root_native import (OUT, focused_choice, menu_state, open_page, root_probe,
                                                                 shot, without_glyph)
from tools.walkthroughs import saved_settings

SET_UP = 5
STYLES = ['STOCK', 'X100VI']            # xt3_menu_style.c style_labels

pytestmark = [pytest.mark.slow, pytest.mark.focalized_ui_cpu_seconds(3600),
              pytest.mark.timeout(3600)]


@pytest.fixture(scope='module')
def camera():
    from emulator.viewer.camera_catalog import CameraCatalog
    from emulator.viewer.xt3_511.card import CardBuild
    from tools.sd_boot import xp4_mods
    OUT.mkdir(parents=True, exist_ok=True)
    work = tempfile.mkdtemp(prefix='xt3-menu-style-', dir=OUT)
    mods, card = Path(work) / 'mods', Path(work) / 'card'
    xp4_mods.request_build('xt3-511', ['fujimod', 'focalized-ui'], mods)
    xp4_mods.compose_sd_card('xt3-511', mods, card, packing='packed', variant='production', sd_card_read='rom')
    catalog = CameraCatalog.load('xt3-511')
    inventory = CardBuild.load(card, mods, firmware_id=catalog.data['firmware_id'],
                               firmware_sha256=catalog.data['firmware_sha256'])
    return catalog.implementation('camera')(inventory, Path(work) / 'run', catalog=catalog)


def style_row(camera):
    """From a freshly opened page: SET UP > FUJIMOD SET-UP, with MENU STYLE focused."""
    camera.press('left', until=lambda: menu_state(camera)['rail'] == 1, description='the rail focus')
    while menu_state(camera)['tab'] != SET_UP:
        before = menu_state(camera)['tab']
        camera.press('down', until=lambda before=before: menu_state(camera)['tab'] != before,
                     description='the next tab')
    camera.press('right', until=lambda: menu_state(camera)['rail'] == 0, description='the row focus')
    enter_group(camera, 'FUJIMOD SET-UP')


def tree_up(camera):
    """The menu page is open again, drawn by the shared menu stack (xt3_root.c xt3_tree)."""
    from emulator.viewer.xt3_511 import focal_nav as nav
    return nav.local_int(camera, 'xt3_tree') == 1 and root_probe(camera)['shown'] == 1


def test_xt3_menu_style(camera):
    assert root_probe(camera)['registered'] == 1 and root_probe(camera)['error'] == 0
    open_page(camera)
    style_row(camera)
    state = menu_state(camera)
    assert state['rows'] == 1 and without_glyph(state['labels'][0]) == 'MENU STYLE', state
    assert state['values'][0] == 'STOCK', state
    shot(camera, 'r5a-fujimod-setup.png')
    camera.press('menu_ok', until=lambda: menu_state(camera)['picker'] == 1, description='the MENU STYLE picker')
    state = menu_state(camera)
    assert state['choices'] == len(STYLES) and state['picker_labels'][:len(STYLES)] == STYLES, state
    shot(camera, 'r5a-style-picker.png')
    camera.press('down', until=lambda: focused_choice(menu_state(camera)) == 'X100VI', description='X100VI')
    camera.press('menu_ok', until=lambda: tree_up(camera), description='the X100VI menu')
    camera.settle(300_000_000)
    document = saved_settings.saved(camera)
    assert isinstance(document, dict), document
    assert document['menu']['style'] == 'x100vi'
