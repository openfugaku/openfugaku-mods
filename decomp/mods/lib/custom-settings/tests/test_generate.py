"""Each processor's CUSTOM SETTINGS registry, generated from recipe.schema.json."""
import copy
import importlib.util
import json
from pathlib import Path

import pytest

COMPONENT = Path(__file__).resolve().parents[1]
_spec = importlib.util.spec_from_file_location('custom_settings_generate', COMPONENT / 'generate.py')
generate = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(generate)
SCHEMA = json.loads(generate.SCHEMA.read_text())


def test_checked_files_match_a_fresh_generation():
    stale = [name for name, text in generate.outputs().items()
             if not (COMPONENT / name).is_file() or (COMPONENT / name).read_text() != text]
    assert not stale, 'run decomp/mods/lib/custom-settings/generate.py: ' + ', '.join(stale)


def test_a_processor_enrolls_only_its_settings():
    for processor in generate.processors():
        assert (COMPONENT / processor / 'lib.json').is_file()
        header = generate.custom_settings(SCHEMA, processor)[0]
        for entry in SCHEMA['x-custom-settings']:
            enrolled = f"    FM_CUSTOM_{entry['id'].upper()},\n" in header
            assert enrolled == (processor in entry['processors']), (processor, entry['id'])


def test_a_nested_value_reads_and_writes_its_recipe_field():
    source = generate.custom_settings(SCHEMA, 'xpp')[2]
    assert 'case FM_CUSTOM_VALUE_MIST_TYPE: return (int)recipe->mist.type - 1;' in source
    assert 'case FM_CUSTOM_VALUE_MIST_GRADE: recipe->mist.grade = stored + 1; break;' in source


def test_more_than_twelve_settings_on_one_processor_are_refused():
    schema = copy.deepcopy(SCHEMA)
    template = dict(schema['x-custom-settings'][0], processors=['xpp'])
    while sum('xpp' in entry['processors'] for entry in schema['x-custom-settings']) <= 12:
        schema['x-custom-settings'].append(dict(template, id=f"extra_{len(schema['x-custom-settings'])}"))
    with pytest.raises(generate.GenerationError, match='at most twelve enrolled settings on xpp'):
        generate.custom_settings(schema, 'xpp')


def test_a_processor_outside_the_catalog_is_refused():
    schema = copy.deepcopy(SCHEMA)
    schema['x-custom-settings'][0]['processors'] = ['exr9']
    with pytest.raises(generate.GenerationError, match='catalog SoC IDs'):
        generate.outputs(schema)
