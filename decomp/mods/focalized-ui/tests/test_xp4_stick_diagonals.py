"""The focus stick's diagonals are keys no Focal page binds and every page takes (Focalized_inputStickDiagonal): each
body's numbers for them against its own firmware's names for its keys."""
import json
import subprocess
from pathlib import Path

import pytest

from decomp.mods.focalized_ui.tests.test_xp4_focal_facts import BODIES, defined_facts
from decomp.mods.focalized_ui.tests.test_xp4_stock_handoff import LIBRARIES
from decomp.mods.lib.resources import menu_abi_inputs
from tools.ctest.ninja import HostBuilder, HostLink, HostObject

MOD = Path(__file__).resolve().parents[1]
ROOT = MOD.parents[2]
DIAGONALS = ('8DIR_R_U', '8DIR_R_D', '8DIR_L_D', '8DIR_L_U')


def key_numbers(body):
    name, version = body.split('-')
    path = ROOT / f'fujimod/catalog/firmware/{name}/{version[0]}.{version[1:]}/control-ids.generated.json'
    return {row['name']: row['event'] for row in json.loads(path.read_text(encoding='utf-8'))['debug_keys']}


@pytest.mark.parametrize('body', BODIES)
def test_every_diagonal_is_taken_and_no_other_key(body):
    facts, keys = defined_facts(body), key_numbers(body)
    # The X-T4's diagonals stay stock's: nobody has tried them under a page there, and its target says 0.
    wanted = [] if body == 'xt4-212' else [str(keys[name]) for name in DIAGONALS]
    sources = ['input_profile_xp4.c', 'stick_diagonals_check.c',
               'input_my_menu_xt3_511.c' if body == 'xt3-511' else 'input_my_menu_none.c',
               'input_bindings_xe4_201.c' if body == 'xe4-201' else 'input_bindings_xp4_dials.c']
    flags = ('-std=gnu99', '-Wall', '-Wextra', '-Werror', '-Wno-missing-field-initializers',
             *(f'-D{name}={value:#x}u' for name, value in sorted(facts.items()) if name.startswith('FOCAL_XP4_KEY_')))
    includes = (MOD, *(MOD.parent / name for name in LIBRARIES), ROOT / 'repos/clay',
                *menu_abi_inputs.includes('x70-110'))
    objects = tuple(HostObject(MOD / ('tests' if name.endswith('_check.c') else '.') / name, flags, includes,
                               optional_warnings=False) for name in sources)
    executable = HostBuilder(ROOT, cc='cc').build_check(HostLink(f'xp4-stick-diagonals-{body}', objects))
    subprocess.run([executable, *wanted], check=True, timeout=60)     # about 1 s of CPU; a busy machine takes longer
