"""The X-Processor 4 hand-over to stock's menu (xt3_stock_handoff.c) against a small stock menu, on the host:
xp4_stock_handoff_check.c has the cases. Built with the X-S10 3.11 target's own facts."""
import json
import subprocess
from pathlib import Path

import pytest

from decomp.mods.lib.resources import menu_abi_inputs
from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject
from tools import stock_facts

FOCAL = Path(__file__).resolve().parents[1]
MODS = FOCAL.parent
ROOT = MODS.parents[1]
LIBRARIES = ('lib/menu-provider-stock/xp4/tests/host', 'include', 'lib/focal/xpp-menu-model/include',
             'lib/lifetime/include', 'lib/menu/include', 'lib/menu-kind/include', 'lib/menu-tree/include', 'lib/actions/include',
             'lib/osd-image/xp4/include', 'lib/clay/include', 'lib/focal/components/include', 'lib/focal/ui/include',
             'lib/focal-host/include', 'lib/focal/display-list/include', 'lib/focal/layer-layout/include',
             'lib/focal/motion/include', 'lib/focal/gl-renderer/include', 'lib/focal/layer/include',
             'lib/focal/geometry/include', 'lib/gpu/include', 'lib/screen/include', 'lib/gl/include',
             'lib/rect/include', 'lib/log/include', 'lib/icons', 'lib/icons/include', 'lib/vectors/include',
             'lib/glyphs/include', 'lib/resources/include', 'lib/bindings/include', 'lib/settings/include',
             'lib/event/include', 'lib/menu/xpp/include', 'lib/xpp-osd-publish/include')


def target_facts():
    """The FOCAL_* facts of the X-S10 target as macros. Stock's request words it names by their symbol, which is the
    check's own variable."""
    target = json.loads((MODS / 'targets/xs10-311.json').read_text())
    facts = {name: value for group in target.values() if isinstance(group, dict)
             for name, value in group.items() if name.startswith('FOCAL_X') and isinstance(value, (str, int))}
    for symbol, fact in (('ui_outstanding_requests', 'REQUESTS'), ('ui_machine_states', 'MACHINES')):
        assert symbol in target['symbols'] and f'FOCAL_XP4_STOCK_UI_{fact}' not in facts
    return ''.join(f'#define {name} {value}\n' for name, value in sorted(facts.items()))


@pytest.mark.parametrize('back_leaves', (0, 1), ids=('focus_area_back_is_stocks', 'focus_area_back_leaves'))
def test_a_hand_over_ends_when_stock_has_drawn_its_screen(back_leaves):
    includes = (HostHeader('target_facts.h', target_facts()), FOCAL, stock_facts.include_roots()[1], *(MODS / path for path in LIBRARIES),
                *menu_abi_inputs.includes('x70-110'))
    flags = ('-std=gnu11', '-O1', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-missing-field-initializers', '-include', 'target_facts.h',
             f'-DFOCAL_XT3_FOCUS_AREA_BACK_LEAVES={back_leaves}')
    objects = tuple(HostObject(FOCAL / source, flags, includes, optional_warnings=False)
                    for source in ('xt3_stock_handoff.c', 'input_profile_xp4.c', 'input_bindings_xp4_dials.c',
                                   'input_my_menu_none.c', 'tests/xp4_stock_handoff_check.c'))
    executable = HostBuilder(ROOT, cc='cc').build_check(HostLink(f'xp4-stock-handoff-{back_leaves}', objects))
    subprocess.run([executable], check=True, timeout=60)     # 2.3 to 4.5 s of CPU; a busy machine takes longer
