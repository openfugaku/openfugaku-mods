"""Custom settings, the recipe schema and their owners agree.

Reads coverage.json, the recipe schema and the mods' sources. No build, no
emulator. Release validation checks every release body's SHOOTING MENU
against coverage.json with that body's menu labels
(tools/release_validation.py, check_custom_settings).
"""
import json
from pathlib import Path
import re
import subprocess

MODS = Path(__file__).resolve().parents[3]
ROOT = MODS.parents[1]
COMPONENT = Path(__file__).resolve().parents[1]
SCHEMA = json.loads((MODS/'lib/settings/schemas/recipe.schema.json').read_text())
COVERAGE = json.loads((COMPONENT/'coverage.json').read_text())
SETTINGS = [entry['id'] for entry in SCHEMA['x-custom-settings']]
PROCESSORS = {entry['id']: entry['processors'] for entry in SCHEMA['x-custom-settings']}


# Owner declarations use these build guards. A shared source may define
# both owners once, or put separate declarations in opposite branches.
def _owner_backends(lines, line_number, *, xpp_source=False):
    shared = frozenset(['shared'])
    xpp = frozenset(['xpp'])
    both = shared | xpp
    guards = {
        'defined(XPP_TARGET)': xpp,
        'defined(XPP_RECIPES_FILES)': xpp,
        'defined(XP4_TARGET)': frozenset(),
        'defined(XPP_TARGET)||defined(XP4_TARGET)': xpp,
        '!defined(XPP_TARGET)||defined(XPP_RECIPES_FILES)': both,
        # smooth-skin's own name for defined(XPP_TARGET) || defined(XP4_TARGET)
        '!defined(SMOOTH_SKIN_CARD)||defined(XPP_RECIPES_FILES)': both,
    }

    def condition(kind, expression):
        text = re.sub(r'\s+', '', expression)
        if kind in ('ifdef', 'ifndef'):
            text = ('!' if kind == 'ifndef' else '') + f'defined({text})'
        if text in guards:
            return guards[text]
        if text.startswith('!') and text[1:] in guards:
            return both - guards[text[1:]]
        return None

    # Ignore unrelated guards that close before the declaration.
    stack = []
    for line in lines[:line_number - 1]:
        directive = re.match(r'^\s*#\s*(if|ifdef|ifndef|elif|else|endif)\b(.*)', line)
        if not directive:
            continue
        kind, text = directive.groups()
        if kind == 'endif':
            stack.pop()
        elif kind in ('else', 'elif'):
            stack[-1].append(both if kind == 'else' else condition(kind, text))
        else:
            stack.append([condition(kind, text)])
    active = xpp if xpp_source else both if stack else shared
    for branches in stack:
        assert None not in branches, f'Unknown custom setting guard at line {line_number}'
        active &= branches[-1].difference(*branches[:-1])
    return active


def _is_shared_feature(path, text):
    """A layered feature's source without processor guards serves every processor."""
    manifest = MODS / path.relative_to(MODS).parts[0] / 'mod.json'
    return (manifest.is_file() and json.loads(manifest.read_text()).get('layer') == 'feature'
            and not re.search(r'\b(XPP_TARGET|XP4_TARGET|XPP_RECIPES_FILES)\b', text))


def owners():
    """Setting id -> tracked mod sources that define FM_CUSTOM_SETTING(id)."""
    found = {}
    listing = subprocess.run(['git', 'ls-files', '-z', '--', MODS.relative_to(ROOT).as_posix()],
                             cwd=ROOT, capture_output=True, check=True)
    for source in listing.stdout.split(b'\0'):
        if not source:
            continue
        relative = Path(source.decode())
        if (relative.suffix != '.c' or 'out' in relative.parts
                or relative.parts[:4] == ('decomp', 'mods', 'lib', 'custom-settings')):
            continue
        path = ROOT / relative
        lines = path.read_text().splitlines()
        for line_number, line in enumerate(lines, 1):
            match = re.match(r'^FM_CUSTOM_SETTING\((\w+)\)', line)
            if not match:
                continue
            backends = (['every'] if _is_shared_feature(path, '\n'.join(lines)) else
                        _owner_backends(lines, line_number, xpp_source='xpp' in relative.parts))
            found.setdefault(match[1], []).extend(backends)
    return found


def test_global_schema_enrollments_name_every_supported_setting():
    assert all(isinstance(reason, str) and reason.strip() for reason in COVERAGE['excluded'].values())
    assert set(COVERAGE['enrolled'].values()) == {setting for setting in SETTINGS if set(PROCESSORS[setting]) - {'xpp'}}
    assert not set(COVERAGE['enrolled']) & set(COVERAGE['excluded'])


# Settings of these processors that are the camera's own: stock's C1-C7 hold them, and no mod owns them there.
STOCK_OWNED = {'grain_effect': {'xpp'}}


def test_each_setting_of_the_schema_has_one_owner_per_supported_processor():
    found = owners()
    assert set(found) == set(SETTINGS), (sorted(set(SETTINGS) - set(found)), sorted(set(found) - set(SETTINGS)))
    for setting, backends in found.items():
        # XPP-specific declarations can share a source file with the shared owner.
        backends = sorted(backends)
        if backends == ['every']:
            continue
        expected = sorted({'xpp' if processor == 'xpp' else 'shared' for processor in PROCESSORS[setting]
                           if processor not in STOCK_OWNED.get(setting, ())})
        assert backends == expected, (setting, backends)


def test_recipe_owners_follow_shared_and_distinct_branches():
    shared = {'shared'}
    xpp = {'xpp'}
    assert _owner_backends([], 1) == shared
    assert _owner_backends([], 1, xpp_source=True) == xpp
    for guard in ('#if !defined(XPP_RECIPES_FILES)', '#ifndef XPP_RECIPES_FILES'):
        assert _owner_backends([guard], 2) == shared
        assert _owner_backends([guard, '#else'], 3) == xpp
    guard = '#if defined(XPP_RECIPES_FILES)'
    assert _owner_backends([guard], 2) == xpp
    assert _owner_backends([guard, '#else'], 3) == shared
    common = '#if !defined(XPP_TARGET) || defined(XPP_RECIPES_FILES)'
    assert _owner_backends([common], 2) == shared | xpp
    assert _owner_backends([common, '#ifdef XPP_TARGET'], 3) == xpp
    assert not _owner_backends([common, '#else'], 3)


def test_each_setting_has_values_and_each_marked_value_a_setting():
    def marked_properties(properties):
        for node in properties.values():
            if 'x-custom-setting' in node:
                yield node['x-custom-setting']
            yield from marked_properties(node.get('properties', {}))

    marked = list(marked_properties(SCHEMA['properties']))
    assert set(marked) == set(SETTINGS)
    assert marked.count('mist') == 2
    assert {key for key, node in SCHEMA['properties']['mist']['properties'].items()
            if node.get('x-custom-setting') == 'mist'} == {'type', 'grade'}
    for entry in SCHEMA['x-custom-settings']:
        assert entry['control'] in ('global', 'from_custom_setting') and entry['title'] == entry['title'].upper()
