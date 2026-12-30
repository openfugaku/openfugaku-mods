"""The planned settings outputs are the files generate.py writes."""
import json
from pathlib import Path
import shutil

import pytest

from decomp.mods.lib.settings import asset_inputs, ctest_generators, generate
from decomp.mods.lib.settings.output_names import VOCABULARY, output_names

# The output names do not depend on which actions a build declares.
CATALOG = {'schema': 1, 'actions': [], 'legacy_enrollments': []}


def files(root):
    return {path.relative_to(root).as_posix() for path in root.rglob('*') if path.is_file()}


@pytest.fixture(scope='module')
def fresh(tmp_path_factory):
    output = tmp_path_factory.mktemp('settings-codecs')
    generate.generate(output, CATALOG)
    return output


def test_names_every_written_file(fresh):
    names = output_names()
    assert len(set(names)) == len(names)
    assert set(names) == files(fresh)


def test_plans_declare_the_written_files(fresh):
    plan = asset_inputs.plan(None, ())
    assert set(plan.outputs) == {name for name in files(fresh) if '/' not in name}
    outputs, _ = ctest_generators.plan(generate.COMPONENT / 'generate.py', None)
    assert set(outputs) == files(fresh)


def test_a_new_schema_is_named_before_it_is_generated(tmp_path):
    (tmp_path / 'new_thing.schema.json').write_text(json.dumps({'x-output-basename': 'new_thing.generated'}))
    assert {'new_thing.generated.c', 'new_thing.generated.h'} <= set(output_names(tmp_path))


@pytest.mark.parametrize('stale', ('extra', 'edited', 'missing'))
def test_check_refuses_stale_checked_in_files(fresh, tmp_path, monkeypatch, stale):
    committed = tmp_path / 'generated'
    shutil.copytree(fresh, committed, ignore=shutil.ignore_patterns(*VOCABULARY))
    catalog = tmp_path / 'catalog.json'
    catalog.write_text(json.dumps(CATALOG))
    monkeypatch.setattr(generate, 'COMMITTED', committed.resolve())
    monkeypatch.setattr('sys.argv', ['generate.py', '--check', '--out', str(committed),
                                     '--action-catalog', str(catalog)])
    generate.main()
    if stale == 'extra':
        (committed / 'generation.json').write_text('{}\n')
    elif stale == 'edited':
        with (committed / 'recipe.h').open('a') as header:
            header.write('\n')
    else:
        (committed / 'codecs.h').unlink()
    with pytest.raises(SystemExit) as refused:
        generate.main()
    assert refused.value.code == 1
