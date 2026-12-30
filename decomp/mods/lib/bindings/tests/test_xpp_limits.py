"""The menu room fm_control_limits.h states for a body of the xpp binding engine fits that body's generated catalog.

core/control_rows.c asserts the same when an image compiles; these checks need no image."""
import json
from pathlib import Path
import re

import pytest

from decomp.mods.lib.bindings.gen_catalog import generate_selected

LIB = Path(__file__).resolve().parents[1]
TARGETS = LIB.parents[1] / 'targets'
LIMITS = LIB / 'xpp/include/fm_control_limits.h'
# Each body's target file and the switches its builds define (its target header's, and the processor's).
BODIES = {
    'xt20-211': (TARGETS / 'xt20-211.json', {'FM_XT20_STOCK_MENU'}),
    'xe3-132': (TARGETS / 'xe3-132/device-1/xe3-132.json', {'FM_XT20_STOCK_MENU', 'XPP_CONTROLS_XE3'}),
    'xt3-511': (TARGETS / 'xt3-511.json', {'XP4_TARGET'}),
}
ACTIONS = ('aspect_ratio', 'digital_focal_length', 'next_framing_guideline', 'next_photometry', 'raw_view',
           'select_recipe', 'set_hyperfocal', 'snap_focus', 'software_nd', 'surround_view')


def limits(switches):
    """The numbers the header defines with these switches."""
    found, taken = {}, []           # taken: [this branch is read, one of the chain was]
    for line in LIMITS.read_text().splitlines()[2:-1]:      # without the include guard
        word = line.split()
        if not word or not word[0].startswith('#'):
            continue
        names = re.findall(r'\b(?:FM_XT20_STOCK_MENU|XPP_CONTROLS_XE3|XP4_TARGET)\b', line)
        if word[0] == '#ifdef':
            taken.append([names[0] in switches] * 2)
        elif word[0] == '#elif':
            here = not taken[-1][1] and names[0] in switches
            taken[-1] = [here, taken[-1][1] or here]
        elif word[0] == '#else':
            taken[-1] = [not taken[-1][1], True]
        elif word[0] == '#endif':
            taken.pop()
        elif all(read for read, _ in taken) and word[-1].isdigit():
            found[word[1]] = int(word[-1])
    assert not taken
    return found


@pytest.mark.parametrize('firmware', sorted(BODIES))
def test_the_catalog_fits_the_room_the_menus_reserve(firmware, tmp_path):
    path, switches = BODIES[firmware]
    header = TARGETS / f'{firmware}.h'
    for switch in switches - {'XP4_TARGET'}:
        assert re.search(rf'^#define {switch} 1$', header.read_text(), re.M), switch
    room = limits(switches)
    generate_selected(tmp_path, json.loads(path.read_text()), {
        'schema': 1, 'legacy_enrollments': [],
        'actions': [dict(identifier=name, saved_name=name, assign=4, owner=name) for name in ACTIONS]})
    catalog = (tmp_path / 'bindings_catalog.h').read_text()

    def number(name):
        return int(re.search(rf'^#define {name} (\d+)$', catalog, re.M)[1])

    def rows(name):
        return re.findall(r'X\((\w+), \w+, \d+, "[^"]*", (\w+)\)',
                          re.search(rf'^#define {name}\(X\) (.*)$', catalog, re.M)[1])

    listed = rows('FUJIMOD_BINDING_DIAL_MENU_ROWS' if 'FM_XT20_STOCK_MENU' in switches else 'FUJIMOD_BINDING_MENU_ROWS')
    pages = sum(1 << place for place, (_, kind) in enumerate(listed) if kind == 'POSITION')
    assert room['FM_CONTROL_PAGES'] == pages
    assert room['FM_CONTROL_ROWS'] == len(listed) + room.get('FM_CONTROL_BUTTON_ROWS', 0)
    assert room.get('FM_CONTROL_LIST_ROWS', len(listed)) == len(listed)
    assert number('FUJIMOD_BINDING_POSITION_COUNT') + 1 <= room['FM_CONTROL_PAGE_ROWS']
    assert number('FUJIMOD_BINDING_VALUE_CHOICES') <= room['FM_CONTROL_VALUES']
    offered = re.search(r'^#define FUJIMOD_XPP_PROVIDER_ACTIONS\(X\) (.*)$', catalog, re.M)[1].count('X(')
    assert 1 + number('FUJIMOD_STOCK_ACTION_COUNT') + offered <= room['FM_CONTROL_OPTIONS']
