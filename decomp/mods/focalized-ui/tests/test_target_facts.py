"""Target allocation and task facts must be explicit and firmware-qualified:
Focalized UI's and the FocalUI runtime's generators."""
import importlib.util
import io
import json
from pathlib import Path
from unittest.mock import patch

import pytest

from tools import firmware_registry as registry
from tools import stock_facts


def load(relative):
    spec = importlib.util.spec_from_file_location(
        'gen_target_facts_' + relative.replace('/', '_').replace('-', '_'),
        registry.ROOT / relative / 'gen_target_facts.py')
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    module.RELATIVE = relative
    return module


GENERATORS = [load('decomp/mods/focalized-ui'), load('decomp/mods/lib/focal-host/exr2')]
FACTS = [(generator, name) for generator in GENERATORS for name in generator.FACTS]


def generator_id(generator):
    return generator.RELATIVE.rsplit('/', 1)[-1]


def fact_id(pair):
    return pair[1]


def changed_document(generator, document, firmware_id='x70-110'):
    path = generator.HERE / f'target-facts/{firmware_id}.json'
    read_bytes = Path.read_bytes

    def read(selected):
        if selected == path:
            return json.dumps(document).encode()
        return read_bytes(selected)

    return patch.object(Path, 'read_bytes', read)


def document(generator, firmware_id='x70-110'):
    return json.loads((generator.HERE / f'target-facts/{firmware_id}.json').read_bytes())


@pytest.mark.parametrize('generator', GENERATORS, ids=generator_id)
def test_target_header_and_input_receipts(tmp_path, generator):
    inputs = generator.generate(tmp_path, 'x70-110')
    header = (tmp_path / generator.OUTPUT).read_text()
    for name, (macro, _, _, _) in generator.FACTS.items():
        value = document(generator)['facts'][name]['value']
        assert f'#define {macro} {value}u' in header
    assert f'{generator.RELATIVE}/target-facts/x70-110.json' in inputs
    assert f'{generator.RELATIVE}/gen_target_facts.py' in inputs


@pytest.mark.parametrize('firmware_id,setting', [('x70-110', 61), ('xe2-411', 60), ('xe2s-111', 60)])
def test_runtime_uses_the_target_language_setting(tmp_path, firmware_id, setting):
    runtime = GENERATORS[1]
    inputs = runtime.generate(tmp_path, firmware_id)
    assert f'#define FM_FOCAL_LANGUAGE_SETTING {setting}u' in (
        tmp_path / runtime.SETTINGS_OUTPUT).read_text()
    assert str((stock_facts.firmware_file(registry.load(firmware_id), 'facts.json')).relative_to(registry.ROOT)) in inputs


@pytest.mark.parametrize('pair', FACTS, ids=fact_id)
def test_every_missing_fact_refuses_by_name(tmp_path, pair):
    generator, name = pair
    facts = document(generator)
    del facts['facts'][name]
    with changed_document(generator, facts), pytest.raises(generator.StockInputError, match=name):
        generator.generate(tmp_path, 'x70-110')
    assert not (tmp_path / generator.OUTPUT).exists()


@pytest.mark.parametrize('pair', FACTS, ids=fact_id)
@pytest.mark.parametrize('value', [None, True, '7', -1, 0, 2**32])
def test_invalid_fact_refuses_by_name(tmp_path, pair, value):
    generator, name = pair
    facts = document(generator)
    if value == 0 and generator.FACTS[name][1] == 0:
        value = -1
    facts['facts'][name]['value'] = value
    with changed_document(generator, facts), pytest.raises(generator.StockInputError, match=name):
        generator.generate(tmp_path, 'x70-110')
    assert not (tmp_path / generator.OUTPUT).exists()


@pytest.mark.parametrize('generator', GENERATORS, ids=generator_id)
def test_fact_changes_drive_the_header(tmp_path, generator):
    facts = document(generator)
    for name, (_, minimum, maximum, _) in generator.FACTS.items():
        if facts['facts'][name].get('kind') == 'body-control':
            # Checked against the body catalog, so no other value is valid.
            continue
        value = facts['facts'][name]['value']
        if value + 8 <= maximum:
            facts['facts'][name]['value'] = value + 8
        elif value - 8 >= minimum:
            facts['facts'][name]['value'] = value - 8
        else:
            # A narrow range such as a 0/1 policy flag: its other end.
            facts['facts'][name]['value'] = minimum if value != minimum else maximum
    with changed_document(generator, facts):
        generator.generate(tmp_path, 'x70-110')
    header = (tmp_path / generator.OUTPUT).read_text()
    for name, (macro, _, _, _) in generator.FACTS.items():
        assert f'#define {macro} {facts["facts"][name]["value"]}u' in header


@pytest.mark.parametrize('generator', GENERATORS, ids=generator_id)
@pytest.mark.parametrize('key', ['firmware_id', 'firmware_sha256', 'schema'])
def test_wrong_identity_refuses(tmp_path, generator, key):
    facts = document(generator)
    facts[key] = 'wrong'
    with changed_document(generator, facts), \
            pytest.raises(generator.StockInputError, match='identity'):
        generator.generate(tmp_path, 'x70-110')


@pytest.mark.parametrize('generator', GENERATORS, ids=generator_id)
def test_another_target_does_not_borrow_x70_facts(tmp_path, generator):
    first = next(iter(generator.FACTS))
    # X30 has no target-facts document for either generator.
    with pytest.raises(generator.StockInputError, match=f'x30-103: no {first} fact'):
        generator.generate(tmp_path, 'x30-103')


@pytest.mark.parametrize('generator', GENERATORS, ids=generator_id)
def test_missing_fact_uses_build_target_refusal_protocol(tmp_path, generator):
    name = next(reversed(generator.FACTS))
    facts = document(generator)
    del facts['facts'][name]
    stderr = io.StringIO()
    argv = ['gen_target_facts.py', '--out', str(tmp_path), '--target',
            str(registry.ROOT / 'decomp/mods/targets/x70-110.json'),
            '--inputs', str(tmp_path / 'inputs.json')]
    with changed_document(generator, facts), patch('sys.argv', argv), patch('sys.stderr', stderr):
        with pytest.raises(SystemExit) as result:
            generator.run_generator(generator.generate)
    assert result.value.code == 78
    refusal = json.loads(stderr.getvalue())
    assert refusal['kind'] == 'target-input'
    assert name in refusal['message']
    assert not (tmp_path / 'inputs.json').exists()


EXR2 = ['x70-110', 'xe2-411', 'xe2s-111']


@pytest.mark.parametrize('firmware_id', EXR2)
def test_every_exr2_body_switches_stock_mode_directly(tmp_path, firmware_id):
    """Stock's mode follows the app's root by Focalized_directRootMode on every
    EXR II body: no body falls back to the menu driver's keys (#1391)."""
    generator = GENERATORS[0]
    generator.generate(tmp_path, firmware_id)
    header = (tmp_path / generator.OUTPUT).read_text()
    for name, (macro, _, _, _) in generator.ROOT_MODE_FACTS.items():
        value = document(generator, firmware_id)['facts'][name]['value']
        assert f'#define {macro} {value}u' in header
    assert 'FOCALIZED_STOCK_MODE_FOLLOWS_ROOT' not in header


def test_focal_owned_controllers_need_their_facts(tmp_path):
    generator = GENERATORS[0]
    facts = document(generator, 'xe2s-111')
    facts['facts']['focalized_ui_focal_owned_controllers']['value'] = 1
    with changed_document(generator, facts, 'xe2s-111'), \
            pytest.raises(generator.StockInputError, match='focalized_ui_focal_owned_controllers'):
        generator.generate(tmp_path, 'xe2s-111')


@pytest.mark.parametrize('firmware_id', ['x70-110', 'xe2-411', 'xe2s-111'])
def test_live_sound_needs_the_active_record_fields(tmp_path, firmware_id):
    generator = GENERATORS[0]
    facts = document(generator, firmware_id)
    generator.generate(tmp_path, firmware_id)
    for name in generator.LIVE_SOUND_FACTS:
        field = facts['facts'].pop(name)
        with changed_document(generator, facts, firmware_id), pytest.raises(generator.StockInputError, match=name):
            generator.generate(tmp_path, firmware_id)
        facts['facts'][name] = field
    for field in ('setting', 'origin'):
        name = f'focalized_ui_live_snapshot_{field}_offset'
        facts['facts'][name]['value'] += 4
        with changed_document(generator, facts, firmware_id), pytest.raises(generator.StockInputError, match=name):
            generator.generate(tmp_path, firmware_id)
        facts['facts'][name]['value'] -= 4
