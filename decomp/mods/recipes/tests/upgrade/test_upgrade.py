"""Version 1 recipe files, which Fujimod 0.3.1 and older saved, read as version 2."""
import json
from pathlib import Path
import subprocess

import pytest

from tools.ctest.ninja import HostBuilder
from tools.ctest.run import load_checks

HERE = Path(__file__).resolve().parent
ROOT = Path(__file__).resolve().parents[5]
MOD = Path(__file__).resolve().parents[2]
VERSION_1 = HERE / 'version1'
SCHEMA = MOD.parent / 'lib/settings/schemas/recipe.schema.json'

# Where version 2 keeps each field it moved or renamed. A field that is not here kept its name and value.
MOVED = {
    'high_iso_nr': 'noise_reduction', 'white_balance': 'white_balance.mode', 'wb_kelvin': 'white_balance.kelvin',
    'white_balance_red': 'white_balance.shift_red', 'white_balance_blue': 'white_balance.shift_blue',
    'grain_roughness': 'grain.roughness', 'grain_size': 'grain.size', 'iso': 'shooting.iso',
    'exposure_compensation_thirds': 'shooting.exposure_compensation', 'photometry': 'shooting.photometry',
    'auto_iso1': 'shooting.auto_iso.preset_1', 'auto_iso2': 'shooting.auto_iso.preset_2',
    'auto_iso3': 'shooting.auto_iso.preset_3', 'halation_strength': 'halation.strength',
    'halation_color': 'halation.color', 'halation_size': 'halation.size', 'light_leaks': 'light_leaks.level',
    'light_leaks_color': 'light_leaks.color', 'light_leaks_expired': 'light_leaks.expired',
    'film_borders': 'film_borders.enabled', 'film_borders_style': 'film_borders.style',
    'date_stamp': 'date_stamp.enabled', 'date_stamp_style': 'date_stamp.style',
    'date_stamp_format': 'date_stamp.format', 'date_stamp_corner': 'date_stamp.corner',
    'matte_enabled': 'matte.enabled', 'matte_color': 'matte.color', 'matte_border': 'matte.border',
    'matte_shrink': 'matte.shrink', 'matte_ratio': 'matte.ratio',
}
SWITCHES = {'negative', 'light_leaks_expired', 'film_borders', 'date_stamp', 'matte_shrink'}
TONES = {
    '': {},
    'vignette weak': {'vignette': 'weak'}, 'vignette medium': {'vignette': 'medium'},
    'vignette strong': {'vignette': 'strong'}, 'vignette off': {'vignette': 'off'},
    'rolloff off': {'highlight_rolloff': 'off'}, 'rolloff weak': {'highlight_rolloff': 'weak'},
    'rolloff strong': {'highlight_rolloff': 'strong'},
    'shadows purple weak, highlights orange strong, balance -1': {'split_toning': {
        'shadows_color': 'violet', 'shadows_strength': 'weak', 'highlights_color': 'orange',
        'highlights_strength': 'strong', 'balance': -1}},
    'WC +2 MG -3': {'monochromatic_color': {'warm_cool': 2, 'magenta_green': -3}},
    'MG +9': {'monochromatic_color': {'magenta_green': 9}},
}


@pytest.fixture(scope='module')
def program():
    check, = load_checks(ROOT, [HERE / 'c-tests.json'])
    return HostBuilder(ROOT).build_check(check)


def convert(program, paths):
    result = subprocess.run([str(program), *map(str, paths)], capture_output=True, text=True, timeout=20)
    assert result.returncode == 0, (result.returncode, result.stdout, result.stderr)
    return result.stdout.splitlines()


def convert_documents(program, folder, documents):
    paths = []
    for number, document in enumerate(documents):
        paths.append(folder / f'{number}.JSN')
        paths[-1].write_text(document if isinstance(document, str) else json.dumps(document))
    return convert(program, paths)


def values(name, field):
    """Every named value of a version 1 field, or its bounds."""
    if field['type'] == 'object':
        return [{key: value} for key, inner in field['properties'].items() for value in values(key, inner)]
    if 'enum' in field:
        return field['enum']
    if field['type'] == 'boolean':
        return [False, True]
    if name == 'iso':
        return [-1, -2, -3, 0, 64, 80, 100, 160, 200, 250, 320, 400, 500, 640, 800, 1000, 1250, 1600, 2000, 2500,
                3200, 4000, 5000, 6400, 10000, 12800, 25600, 51200]
    if name == 'tone_effects':
        return [text for text in TONES if 'WC' not in text and 'MG' not in text]
    if name == 'monochromatic_color':
        return [text for text in TONES if not text or 'WC' in text or 'MG' in text]
    if field['type'] == 'string':
        return ['', 'text']
    return [field['minimum'], field['maximum']]


def version_2(name, value):
    """The version 2 members a version 1 field becomes."""
    if name == 'v' or (name == 'iso' and value in (0, 64, 80)):
        return {}
    if name in ('tone_effects', 'monochromatic_color'):
        return TONES[value]
    if name in SWITCHES:
        value = value == 'on'
    elif name == 'light_leaks':
        value = {'off': 'off', 'subtle': 'low', 'strong': 'high'}[value]
    elif name == 'iso':
        value = f'auto_{-value}' if value < 0 else str(value)
    for part in reversed(MOVED.get(name, name).split('.')):
        value = {part: value}
    return value


def test_files_the_camera_saved(program):
    kodachrome, chris, cashmere, sepia = map(json.loads, convert(program, [
        VERSION_1 / name for name in ('KODAC000.JSN', 'CHRISCLS.JSN', 'CASHMERE.JSN', 'SEPIAXT.JSN')]))
    assert kodachrome['schema_version'] == 2
    assert kodachrome['white_balance'] == {'mode': 'daylight', 'shift_blue': -3}
    assert kodachrome['shooting'] == {'iso': 'auto_1', 'auto_iso': {'preset_1': {'maximum': 3200}}}
    assert kodachrome['noise_reduction'] == -2
    assert kodachrome['matte'] == {'enabled': 'off'}
    assert kodachrome['based_on'] == 'KODACH64.JSN'
    assert chris['white_balance'] == {'mode': 'kelvin', 'kelvin': 6300}
    assert chris['grain'] == {'roughness': 'weak'}
    original = json.loads((VERSION_1 / 'CASHMERE.JSN').read_text())
    assert set(cashmere['overrides']) == set(original['overrides'])
    assert cashmere['white_balance'] == {'mode': 'kelvin', 'kelvin': 5600, 'shift_red': 2, 'shift_blue': -3}
    assert sepia['noise_reduction'] == -2 and sepia['shooting']['iso'] == 'auto_1'
    for name, converted in (('KODAC000.JSN', kodachrome), ('CHRISCLS.JSN', chris)):
        old = json.loads((VERSION_1 / name).read_text())
        for key in ('name', 'author', 'source_url', 'source_attribution', 'description', 'highlight', 'shadow'):
            assert converted.get(key) == old.get(key)


def test_every_version_1_value_is_read(program, tmp_path):
    fields = json.loads((VERSION_1 / 'recipe.schema.json').read_text())['properties']
    fields = {name: field for name, field in fields.items() if name not in ('stock_choices', 'overrides')
              and not (field['type'] == 'object' and 'properties' not in field)}
    assert len(fields) > 40
    cases = [(name, value) for name, field in fields.items() for value in values(name, field)]
    documents = [{'v': 1, name: value} for name, value in cases]
    documents += [{'v': 1, 'overrides': {'xprocessor2': {name: value}}} for name, value in cases if name != 'v']
    expected = [{'schema_version': 2, **version_2(name, value)} for name, value in cases]
    expected += [{'schema_version': 2, 'overrides': {'xprocessor2': version_2(name, value)}}
                 for name, value in cases if name != 'v']
    lines = convert_documents(program, tmp_path, documents)
    wrong = [(document, line) for document, line, right in zip(documents, lines, expected, strict=True)
             if line.startswith(('error', 'current')) or json.loads(line) != right]
    assert not wrong


def test_iso_version_2_does_not_have_is_left_out(program, tmp_path):
    lines = convert_documents(program, tmp_path, [{'name': 'A', 'iso': iso} for iso in (0, 64, 80, 100)])
    assert [json.loads(line).get('shooting') for line in lines] == [None, None, None, {'iso': '100'}]


def test_version_2_and_bad_files(program, tmp_path):
    preloaded = sorted((MOD / 'optional/preloaded/FUJIMOD/RECIPES').glob('*.JSN'))
    assert preloaded and set(convert(program, preloaded)) == {'current'}
    lines = convert_documents(program, tmp_path, [
        {'name': 'Plain'}, {'negative': True}, {'white_balance': {'mode': 'kelvin'}},
        {'v': 1, 'tone_effects': 'shadows medium'}, {'v': 1, 'light_leaks_expired': 'maybe'},
        {'v': 1, 'iso': 130}, {'v': 1, 'overrides': {'xprocessor2': 3}}, '{"v":1', '[]',
        '{"schema_version":2,"overrides":{"xprocessor2":{"wb_kelvin":5600}}}'])
    assert lines[:3] == ['current'] * 3
    assert all(line.startswith('error') for line in lines[3:9])
    assert json.loads(lines[9]) == {'schema_version': 2,
                                    'overrides': {'xprocessor2': {'white_balance': {'kelvin': 5600}}}}


def test_a_full_length_file_fits(program, tmp_path):
    """Indented as the camera writes it, a file of the longest length converts to a shorter one."""
    fields = {'name': 'Long', 'white_balance': 'kelvin', 'wb_kelvin': 5600, 'white_balance_red': 2, 'iso': -1,
              'auto_iso1': {'base': 200, 'maximum': 3200}, 'auto_iso2': {'base': 200}, 'film_borders': 'on',
              'grain_roughness': 'weak', 'high_iso_nr': -2, 'light_leaks': 'subtle', 'date_stamp': 'on'}
    filler = 2048 - len(json.dumps({**fields, 'description': ''}, indent=2))
    schema = json.loads((VERSION_1 / 'recipe.schema.json').read_text())['properties']
    for key in ('description', 'source_url', 'source_attribution', 'based_on', 'remixed_by', 'author'):
        fields[key] = 'x' * min(schema[key]['maxLength'], max(0, filler - 60))
        filler = 2048 - len(json.dumps(fields, indent=2))
    text = json.dumps(fields, indent=2)
    text += '\n' * (2048 - len(text))
    assert len(text) == 2048
    line, = convert_documents(program, tmp_path, [text])
    assert json.loads(line)['source_url'] == fields['source_url']


def test_a_new_schema_version_needs_a_conversion():
    """Raising the version refuses every recipe already on an SD card until upgrade.c converts it.

    To raise it: freeze the current schema beside version1/, convert its files in upgrade.c, test every
    value as above, and only then change the number here."""
    version = json.loads(SCHEMA.read_text())['properties']['schema_version']
    assert version['minimum'] == version['maximum'] == 2


def test_every_source_list_that_reads_recipes_converts_them():
    """A body's own source list replaces its processor's, so it can lose upgrade.c without a merge conflict."""
    readers = {str(path.relative_to(MOD)) for path in MOD.rglob('*.c')
               if 'tests' not in path.parts and path.name != 'upgrade.c' and 'FM_RecipeUpgrade(' in path.read_text()}
    assert readers

    def source_lists(value, where='mod.json'):
        if isinstance(value, dict):
            for key, item in value.items():
                if key == 'sources':
                    yield where, item
                else:
                    yield from source_lists(item, f'{where}.{key}')

    missing = [where for where, sources in source_lists(json.loads((MOD / 'mod.json').read_text()))
               if readers.intersection(sources) and 'upgrade.c' not in sources]
    assert not missing
