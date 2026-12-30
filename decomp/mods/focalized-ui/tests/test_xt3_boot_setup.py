"""X-T3 5.11 emulator coverage for SET UP > FUJIMOD SET-UP > BOOT SETUP (sd-autostart) in MENU STYLE X100VI.

One cold boot of a production SD card with fujimod, sd-autostart and Focalized UI. MENU opens the STOCK look's
page, whose FUJIMOD SET-UP holds MENU STYLE alone; MENU STYLE > X100VI reopens the menu on the shared FUJIMOD
SET-UP page. The test goes to BOOT SETUP, chooses AUTOMATIC and checks that the mod installed the patch of flash
block 0 (state PATCHED, result 0, one run), then chooses MANUAL and checks that it removed it (state UNINSTALLED,
result 0, a second run). While the mod works, DO NOT TURN OFF THE CAMERA shows over the page (MenuModal); the
test checks that it was shown and that it is gone once the work finished, and that the row shows the installed
state after each change.
"""
import struct
import tempfile
from pathlib import Path

import pytest

from decomp.mods.focalized_ui.tests.xt3_mod_rows_support import enter_group
from decomp.mods.focalized_ui.tests.test_xt3_root_native import OUT, focused_choice, menu_state, open_page, root_probe
from decomp.mods.focalized_ui.xt3.walkthroughs.x100vi_menu import _observed, _settled, _text, _tree_up
from decomp.mods.focalized_ui.xt3.walkthroughs.x100vi_setup import BOOT_LIMIT, _focus, _open_picker, _press
from tools.focalized_ui.observation import DIALOG_NONE, DIALOG_NOTICE

ROOT = Path(__file__).resolve().parents[4]
SET_UP = 5
MODS = ['fujimod', 'sd-autostart', 'focalized-ui']
PATCHED, UNINSTALLED = 2, 3
MANUAL, AUTOMATIC = 0, 1                # xt3_fujimod_setup.c xt3_boot_choices

pytestmark = [pytest.mark.slow, pytest.mark.focalized_ui_cpu_seconds(3600),
              pytest.mark.timeout(3600)]


@pytest.fixture(scope='module')
def camera():
    from emulator.viewer.camera_catalog import CameraCatalog
    from emulator.viewer.xt3_511.card import CardBuild
    from tools.sd_boot import xp4_mods
    OUT.mkdir(parents=True, exist_ok=True)
    work = tempfile.mkdtemp(prefix='xt3-boot-setup-', dir=OUT)
    mods, card = Path(work) / 'mods', Path(work) / 'card'
    xp4_mods.request_build('xt3-511', [str(ROOT / m) if '/' in m else m for m in MODS], mods)
    xp4_mods.compose_sd_card('xt3-511', mods, card, packing='packed', variant='production', sd_card_read='rom')
    catalog = CameraCatalog.load('xt3-511')
    inventory = CardBuild.load(card, mods, firmware_id=catalog.data['firmware_id'],
                               firmware_sha256=catalog.data['firmware_sha256'])
    camera = catalog.implementation('camera')(inventory, Path(work) / 'run', catalog=catalog)
    camera.mods_elf = mods / 'mods.elf'
    return camera


def value(camera, name):
    return struct.unpack('<i', camera.read(camera.mod_address(name), 4))[0]


def choose(camera, target, caption, line):
    """Apply `target` in the focused BOOT SETUP row's picker; the notice shows while the change runs."""
    _open_picker(camera, 'BOOT SETUP')
    while _observed(camera).option_index != target:
        before = _observed(camera).option_index
        _press(camera, 'down' if target > before else 'up',
               lambda before=before: _observed(camera).option_index != before, 'the option')
    seen = []

    def notice():
        # The change can finish soon after: keep the notice from the read that saw it.
        observed = _observed(camera)
        if observed.modal_dialog == DIALOG_NOTICE:
            seen.append((_text(observed.modal_title), _text(observed.modal_text)))
        return bool(seen)
    camera.press('menu_ok', until=notice, description=f'the {caption} notice')
    title, lines = seen[0]
    assert title == 'BOOT SETUP' and line in lines and 'DO NOT TURN OFF THE CAMERA' in lines, (title, lines)
    camera.wait_until(lambda: _observed(camera).modal_dialog == DIALOG_NONE, f'BOOT SETUP {caption} to finish',
                      instruction_limit=BOOT_LIMIT)
    _settled(camera, f'BOOT SETUP {caption}')
    assert _text(_focus(camera, 'BOOT SETUP').focused_value) == caption


def test_xt3_boot_setup(camera):
    assert root_probe(camera)['registered'] == 1 and root_probe(camera)['error'] == 0
    open_page(camera)
    camera.press('left', until=lambda: menu_state(camera)['rail'] == 1, description='the rail focus')
    while menu_state(camera)['tab'] != SET_UP:
        before = menu_state(camera)['tab']
        camera.press('down', until=lambda before=before: menu_state(camera)['tab'] != before,
                     description='the next tab')
    camera.press('right', until=lambda: menu_state(camera)['rail'] == 0, description='the row focus')
    enter_group(camera, 'FUJIMOD SET-UP')
    camera.press('menu_ok', until=lambda: menu_state(camera)['picker'] == 1, description='the MENU STYLE picker')
    camera.press('down', until=lambda: focused_choice(menu_state(camera)) == 'X100VI', description='X100VI')
    camera.press('menu_ok', until=lambda: _tree_up(camera), description='the X100VI menu')
    _settled(camera, 'the X100VI menu')
    _focus(camera, 'BOOT SETUP')
    assert value(camera, 'SdAutostart_runs') == 0

    choose(camera, AUTOMATIC, 'AUTOMATIC', 'INSTALLING AUTOSTART')
    camera.wait_until(lambda: value(camera, 'SdAutostart_after') == PATCHED and value(camera, 'SdAutostart_runs') == 1
                      and value(camera, 'SdAutostart_phase') == 0, 'the autostart install',
                      instruction_limit=4_000_000_000)
    assert value(camera, 'SdAutostart_result') == 0 and value(camera, 'SdAutostart_installedState') == 1

    choose(camera, MANUAL, 'MANUAL', 'REMOVING AUTOSTART')
    camera.wait_until(lambda: value(camera, 'SdAutostart_after') == UNINSTALLED and value(camera, 'SdAutostart_runs') == 2
                      and value(camera, 'SdAutostart_phase') == 0, 'the autostart removal',
                      instruction_limit=4_000_000_000)
    assert value(camera, 'SdAutostart_result') == 0 and value(camera, 'SdAutostart_installedState') == 0
