"""An install writes only after a backup of internal storage, on every body internal-data-backup has an adapter for.

The X-Processor 4 bodies share one installer. Its backup step is chosen at link time: sd_autostart_backup.c, or
backup_none.c on a body without an adapter, which then installs as before. tests/install_check.c checks the order."""
import json
from pathlib import Path

import pytest

from decomp.tools import mod, mod_sd_card_a7
from tools import build_fujimod

MODS = Path(__file__).resolve().parents[2]
SPEC = json.loads((MODS / 'sd-autostart/mod.json').read_text())
ADAPTERS = json.loads((MODS / 'internal-data-backup/mod.json').read_text())['xp4_targets']
XP4 = sorted(SPEC['xp4_targets'])
WITH_BATTERY_CHECK = {'xs10-311', 'xt4-212'}
WITHOUT_BACKUP = {'xt3-511', 'xpro3-200-xp4', 'xe4-201', 'xt30-201'}


@pytest.mark.parametrize('target', XP4)
def test_the_backup_step_matches_the_body(target):
    loaded = mod.load_mod(str(MODS / 'sd-autostart'))
    selected = mod_sd_card_a7.mod_specification(mod_sd_card_a7.body_for_target(target), loaded['meta'], target)
    names = [Path(source).name for source in selected['sources']]
    steps = [name for name in names if name in ('sd_autostart_backup.c', 'backup_none.c')]
    assert steps == ['backup_none.c' if target in WITHOUT_BACKUP else 'sd_autostart_backup.c']
    # The backup starts on the UI task, through lib/menu.
    assert target in WITHOUT_BACKUP or 'menu' in selected['libs']
    # A body that gets the adapter leaves WITHOUT_BACKUP.
    assert (target in ADAPTERS) == (target not in WITHOUT_BACKUP)
    assert ('internal-data-backup' in mod.mod_dependencies(loaded['meta'], 'sd-autostart', target)) == (target in ADAPTERS)


@pytest.mark.parametrize('target', XP4)
def test_the_battery_check_matches_the_body(target):
    """sd_autostart_battery.c where stock's battery state is located, else battery_none.c, which refuses nothing."""
    loaded = mod.load_mod(str(MODS / 'sd-autostart'))
    selected = mod_sd_card_a7.mod_specification(mod_sd_card_a7.body_for_target(target), loaded['meta'], target)
    names = [Path(source).name for source in selected['sources']]
    checks = [name for name in names if name in ('sd_autostart_battery.c', 'battery_none.c')]
    assert checks == ['sd_autostart_battery.c' if target in WITH_BATTERY_CHECK else 'battery_none.c']


@pytest.mark.parametrize('target', ['xs10-311', 'xt4-212'])
def test_a_release_has_no_installer_without_the_backup(target):
    assert {'sd-autostart', 'internal-data-backup'} <= set(build_fujimod.read_selection(target)['mods'])
    with pytest.raises(ValueError, match='required mods need it: sd-autostart'):
        build_fujimod.read_selection(target, leave_out=['internal-data-backup'])
