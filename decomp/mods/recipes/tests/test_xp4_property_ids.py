"""recipes' setting ids per X-Processor 4 body (lib/stock-settings/xp4/recipe-ids).

- Each listed body's header is generated in the build, and fields.c defines none of the ids itself.
- recipes links the library that generates them, and a body without ids is refused by it.
- Every XP4 mod target either has ids or is in recipes' "unported", never both, so recipes is
  unavailable on every XP4 body without ids.
- The X-T3 5.11 ids come from menu_setting_names. When the image is present, the locator
  must give each id its field's name."""
import json
from pathlib import Path
import re
import subprocess
import sys

import pytest

from decomp.mods.recipes.tests.recipe_ids import GENERATOR, property_ids
from tools import firmware_registry, stock_facts

ROOT = Path(__file__).resolve().parents[4]
MOD = ROOT / 'decomp/mods/recipes'
SPEC = property_ids.table()
TARGETS = list(SPEC['targets'])
RECIPES = json.loads((MOD / 'mod.json').read_text())


def xp4_targets():
    """{target name: firmware id} of every XP4 mod target."""
    found = {}
    for path in sorted((ROOT / 'decomp/mods/targets').glob('*.json')):
        target = json.loads(path.read_text())
        if isinstance(target, dict) and target.get('backend') == 'xp4':
            found[target['name']] = target['firmware']
    return found


def generate(tmp_path, firmware):
    target = tmp_path / 'target.json'
    target.write_text(json.dumps({'firmware': firmware}))
    result = subprocess.run([sys.executable, str(GENERATOR), '--out', str(tmp_path / 'out'), '--target', str(target),
                             '--inputs', str(tmp_path / 'inputs.json')], cwd=ROOT, capture_output=True, text=True)
    return result, tmp_path / 'out' / property_ids.HEADER


@pytest.mark.parametrize('target', TARGETS)
def test_the_build_generates_the_header_of_a_listed_body(tmp_path, target):
    result, header = generate(tmp_path, target)
    assert result.returncode == 0, result.stderr
    assert header.read_text() == property_ids.render(target, SPEC)
    inputs = json.loads((tmp_path / 'inputs.json').read_text())
    assert any(path.endswith('property_ids.json') for path in inputs)
    facts = stock_facts.firmware_file(firmware_registry.load(target), 'facts.json')
    assert str(facts.relative_to(ROOT)) in inputs or str(facts) in inputs


def test_a_body_without_ids_is_refused(tmp_path):
    result, header = generate(tmp_path, 'gfx100s-213')
    assert result.returncode == 78 and not header.exists()
    refusal = json.loads(result.stderr)
    assert refusal['kind'] == 'target-input' and 'unported' in refusal['message']


def test_fields_c_takes_every_id_from_the_header():
    source = (MOD / 'xp4/fields.c').read_text()
    assert f'#include "{property_ids.HEADER}"' in source
    for macro in SPEC['fields']:
        assert not re.search(rf'#\s*define\s+{macro}\b', source), f'fields.c defines {macro} itself'
        assert re.search(rf'\b{macro}\b', source), f'fields.c no longer uses {macro}: drop it from property_ids.json'


def test_a_skippable_field_is_applied_only_where_its_macro_is_defined():
    source = (MOD / 'xp4/fields.c').read_text()
    for macro in property_ids.SKIPPABLE:
        guarded = re.findall(rf'#ifdef {macro}\b(.*?)#(?:else|endif)', source, re.S)
        assert guarded and any(f'apply_key({macro}' in block for block in guarded), macro
        assert len(re.findall(rf'apply_key\({macro}\b', source)) == 1, macro
    for target, source_ in SPEC['targets'].items():
        header = property_ids.render(target, SPEC)
        for macro in source_.get('skip', {}):
            assert not re.search(rf'#\s*define\s+{macro}\b', header), (target, macro)
            assert f'{macro} (' in header and 'is not applied' in header, (target, macro)


def test_recipes_links_the_library_that_generates_the_ids():
    assert 'stock-settings/xp4/recipe-ids' in RECIPES['xp4']['libs']
    assert 'xp4_targets' not in RECIPES


def test_every_xp4_target_has_ids_or_is_unported():
    unported = RECIPES.get('unported', {})
    for target, firmware_id in xp4_targets().items():
        listed = target in SPEC['targets']
        assert listed != (firmware_id in unported), (
            f'{target}: recipes needs either ids in recipe-ids/property_ids.json or an "unported" entry for '
            f'{firmware_id}, not both')
        if not listed:
            assert 'property_ids.json' in unported[firmware_id], unported[firmware_id]


@pytest.fixture(scope='module')
def xt3_locator_names():
    from tools.bringup.locators.corpus import Corpus
    try:
        corpus = Corpus('xt3-511')
    except Exception as error:      # the image is not materialized (Git LFS)
        pytest.skip(f'X-T3 5.11 image unavailable: {error}')
    from tools.bringup.locators import menu_data
    return dict(menu_data.setting_names(corpus))


def test_the_x_t3_ids_name_their_fields(xt3_locator_names):
    ids, _ = property_ids.target_ids('xt3-511', SPEC)
    by_id = {value: name for name, value in xt3_locator_names.items()}
    assert {name: by_id.get(value) for name, value in ids.items()} == {name: name for name in ids}
