"""lib/menu/xp4-text: the X-T3 text resolver hooks and id guards as an SD card build plans them
(the hook symbols are checked against the target)."""
import json
import re

import pytest

from tools import firmware_registry as registry

FIRMWARE = 'xt3-511'
TARGET = registry.ROOT / 'decomp/mods/targets' / f'{FIRMWARE}.json'
# The entry hooks and mid-function sites the library patches, by target symbol.
ENTRIES = ('uilib_text_resolve', 'uilib_text_id_kind', 'uilib_text_origin_x', 'uilib_text_origin_y',
           'uilib_text_cell_width', 'uilib_text_cell_height', 'uilib_text_pitch', 'uilib_text_box_width',
           'uilib_text_lines')
SITES = ('uilib_text_object_id_guard', 'uilib_text_lines_id_guard', 'uilib_text_create_id_guard',
         'uilib_text_box_id_guard', 'uilib_text_scale_dynamic', 'uilib_text_lines_dynamic')
BOUNDS = ('uilib_text_is_id_33b11b4', 'uilib_text_is_id_33b1508', 'uilib_text_is_id_33b1d08',
          'uilib_text_is_id_33b32d8', 'uilib_text_is_id_33b3a30', 'uilib_text_id_bound_33b1214',
          'uilib_text_id_bound_33b2d98', 'uilib_text_id_bound_33b3538', 'uilib_text_id_bound_33b3dc4',
          'uilib_text_id_bound_33d2978', 'uilib_text_id_bound_33d2cac', 'uilib_text_id_bound_36cb0ac',
          'uilib_text_id_bound_36d0da8', 'uilib_text_id_bound_36d0ed8')
PATCHED = ENTRIES + SITES + BOUNDS


def test_every_patched_site_is_a_target_symbol_in_the_arena_and_every_arena_symbol_is_patched():
    symbols = json.loads(TARGET.read_text())['symbols']
    named = {name for name in symbols if name.startswith('uilib_text_')}
    # the measure is documented and patched at its tail; the drawn-text layout is data the hooks read
    assert named == set(PATCHED) | {'uilib_text_measure', 'uilib_text_dynamic_layout'}
    for name in PATCHED:
        assert 0x33b1000 <= int(symbols[name], 16) < 0x3cbf000, name   # the DAT section 7 overlay arena
    assert 0x31f0000 <= int(symbols['uilib_text_dynamic_layout'], 16) < 0x33b1000   # UILIB data below the arena


# Bodies whose target lists its uilib_text_* symbols inline: the sub-library's site list and the
# library's entry hooks patch every one of them, and every site it names is a target symbol.
SITE_BODIES = ('xe4-201', 'xpro3-200-xp4', 'xt30-201')


@pytest.mark.parametrize('target', SITE_BODIES)
def test_a_body_site_list_patches_exactly_its_target_text_symbols(target):
    symbols = json.loads((registry.ROOT / 'decomp/mods/targets' / f'{target}.json').read_text())['symbols']
    named = {name for name in symbols if name.startswith('uilib_text_')}
    library = registry.ROOT / 'decomp/mods/lib/menu/xp4-text'
    assert json.loads((library / 'lib.json').read_text())['xp4']['target_libs'][target] == [
        f'menu/xp4-text/{target}']
    sites = set(re.findall(r'^[A-Z_]+GUARD[A-Z_]*\((uilib_text_\w+)',
                           (library / target / 'sites.c').read_text(), re.MULTILINE))
    assert sites <= named
    getters = {'uilib_text_measure'} if target == 'xt30-201' else set()
    assert named == set(ENTRIES) | sites | getters | {'uilib_text_dynamic_layout'}
