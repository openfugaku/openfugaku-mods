"""Checked run selections and explicit inputs for the host board factory."""
from __future__ import annotations

from copy import deepcopy
from dataclasses import dataclass
from functools import lru_cache
import hashlib
import json
from pathlib import Path
import re

import jsonschema

from emulator.boards.profile import number
from tools import catalog_records, prepared_inputs

ROOT = Path(__file__).resolve().parents[3]
SCHEMA_ROOT = (catalog_records.CATALOG / 'schemas').relative_to(catalog_records.REPOSITORY).as_posix()
CONFIGURATION_ROOT = 'fujimod/configurations/emulator'
INPUT_ROOT = 'tools/bringup/configurations/emulator'


def identifier(value):
    # A dot stands inside a word only (the lens part `xf50mmf1.0-r-wr-lens`), so an identity never names a path.
    if not isinstance(value, str) or not re.fullmatch(r'[a-z0-9]+(?:[.-][a-z0-9]+)*', value):
        raise ValueError('Run selection requires a stable lowercase identity')
    return value


def _unique(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError('Duplicate JSON key: ' + key)
        result[key] = value
    return result


@lru_cache(maxsize=64)
def _validator(path, digest, data):
    return jsonschema.Draft202012Validator(json.loads(data))


_PATHS = {}
_DOCUMENTS = {}


def _selected(path, root):
    """Resolve one document path and its root at first use in the process."""
    key = (str(path), str(root))
    found = _PATHS.get(key)
    if found is None:
        selected, base = Path(path).resolve(), Path(root).resolve()
        if not selected.is_relative_to(base):
            raise ValueError('Run input document must stay within the selected root')
        found = (str(selected), str(base))
        _PATHS[key] = found
    return found


def document(path, *, root=ROOT):
    selected, base = _selected(path, root)
    key = (selected, base)
    cached = _DOCUMENTS.get(key)
    if cached is None:
        data = json.loads(prepared_inputs.read_bytes(selected), object_pairs_hook=_unique)
        if type(data.get('schema')) is not int or data['schema'] != 1:
            raise ValueError('Unsupported catalog or run input schema version')
        uri = data.get('$schema', '')
        prefix = 'https://fujimod.com/schemas/'
        name = uri.removeprefix(prefix)
        if not uri.startswith(prefix) or '/' in name or not name.endswith('.schema.json'):
            raise ValueError('Run input requires a generated schema identity')
        schema = Path(base) / SCHEMA_ROOT / name
        raw = prepared_inputs.read_bytes(schema)
        try:
            _validator(str(schema), hashlib.sha256(raw).hexdigest(), raw).validate(data)
        except jsonschema.ValidationError as error:
            raise ValueError('Run input document differs from its schema: ' + error.message) from error
        cached = data
        _DOCUMENTS[key] = cached
    return deepcopy(cached)


def overlay_path(overlay_id, *, root=ROOT, private=False):
    base = Path(root) / (INPUT_ROOT if private else CONFIGURATION_ROOT)
    matches = sorted(base.glob('*/overlays/' + identifier(overlay_id) + '.json'))
    if len(matches) != 1:
        raise ValueError('Run overlay must resolve exactly once: ' + overlay_id)
    return matches[0]


def overlay(overlay_id, *, root=ROOT, private=False):
    path = overlay_path(overlay_id, root=root, private=private)
    value = document(path, root=root)
    if value['id'] != overlay_id or value['schema'] != 1:
        raise ValueError('Run overlay identity or schema differs')
    return value


def _options(value, root):
    options = deepcopy(value)
    for name in ('secondary_bus_profile', 'mcu_profile', 'user_journals'):
        if options.get(name) == 'disabled':
            options[name] = None
    if 'hdmi_sink' in options:
        sink = options['hdmi_sink']
        identity = sink.pop('edid')
        path = Path(root) / CONFIGURATION_ROOT / 'assets' / (identifier(identity['id']) + '.edid')
        raw = path.read_bytes()
        if len(raw) != identity['size'] or hashlib.sha256(raw).hexdigest() != identity['sha256']:
            raise ValueError('Run HDMI input identity differs')
        sink['edid_hex'] = raw.hex()
    return options


def _factory_options(preset, root, firmware_id):
    result = _options(preset.get('factory_options', {}), root)
    if result.get('producer_data_profile') == 'recorded-statistics':
        result['producer_data_profile'] = 'captured-rec28-output-under-startup50-experiment'
    selected = preset.get('factory_inputs_id')
    if selected is not None:
        path = Path(root) / 'tools/bringup/factory_inputs' / (identifier(selected) + '.json')
        inputs = document(path, root=root)
        from tools import firmware_registry
        if (inputs['id'] != selected or inputs['firmware_id'] != firmware_id
                or inputs['source_sha256'] != firmware_registry.load(firmware_id)['source']['sha256']):
            raise ValueError('Factory input identity differs from the selected firmware')
        location = Path(inputs['producer_data_fixture'])
        if location.is_absolute() or '..' in location.parts or not (Path(root) / location).resolve().is_relative_to(Path(root).resolve()):
            raise ValueError('Factory input location escapes the selected root')
        result['producer_data_fixture'] = str(location)
    return result


def option_preset(overlay_id, *, root=ROOT, private=False):
    """Select the closed factory options from a named option overlay."""
    value = overlay(overlay_id, root=root, private=private)
    if value['change']['kind'] != 'preset':
        raise ValueError('Option selection requires a run preset')
    configuration = document(Path(root) / CONFIGURATION_ROOT / value['configuration_id'] / 'run.json', root=root)
    return _factory_options(value['change']['preset'], root, configuration['firmware_id'])


@dataclass(frozen=True)
class RunSelection:
    _configuration: dict
    _preset: dict
    paths: tuple[Path, ...]
    root: Path

    @property
    def configuration(self):
        return deepcopy(self._configuration)

    @property
    def preset(self):
        return deepcopy(self._preset)

    @property
    def id(self):
        return self._configuration['id']

    @property
    def firmware_id(self):
        return self._configuration['firmware_id']

    @property
    def digest(self):
        return hashlib.sha256(b''.join(path.read_bytes() for path in self.paths)).hexdigest()

    @property
    def parameters(self):
        """Retain explicit selections when preparing a different firmware input."""
        defaults = self._configuration['overlays']
        public = [path.stem for path in self.paths[1:]
                  if path.is_relative_to(self.root / CONFIGURATION_ROOT) and path.stem not in defaults]
        private = [path.stem for path in self.paths[1:]
                   if path.is_relative_to(self.root / INPUT_ROOT)]
        return dict(configuration_id=self.id, overlays=public, private_overlays=private)

    @property
    def power_on_inputs(self):
        """The run's service-entry reset inputs in place of the body's resting ones, when declared."""
        return deepcopy(self._preset.get('power_on_inputs'))

    @property
    def factory_options(self):
        return _factory_options(self._preset, self.root, self.firmware_id)

    @property
    def firmware_inputs(self):
        selected = self._preset.get('firmware_inputs_id')
        if selected is None:
            return None
        matches = sorted((self.root / 'tools/bringup/firmware_inputs').glob('*/' + identifier(selected) + '.json'))
        if len(matches) != 1:
            raise ValueError('Firmware input recipe must resolve exactly once')
        value = document(matches[0], root=self.root)
        if value['id'] != selected or value['firmware_id'] != self.firmware_id:
            raise ValueError('Firmware input selection differs from run identity')
        return value

    @property
    def execution(self):
        """Return the selected execution: an execution overlay, else the configuration's."""
        return deepcopy(self._preset.get('execution', self._configuration['execution']))



CATALOG_ROOT = catalog_records.CATALOG.relative_to(catalog_records.REPOSITORY).as_posix()


@lru_cache(maxsize=8)
def _firmware_starts(root):
    """{firmware id: start} from every catalog firmware record under the root."""
    return {record['id']: record.get('start')
            for path in sorted((Path(root) / CATALOG_ROOT / 'firmware').glob('*/*/firmware.json'))
            for record in [json.loads(path.read_bytes())]}


def _resolved(configuration, root):
    """The run with what its records hold: the firmware's start, and the body's
    resting startup inputs with the run's power-on settings (EXR II)."""
    configuration = deepcopy(configuration)
    if configuration.get('start') is None:
        configuration['start'] = _firmware_starts(str(root)).get(configuration['firmware_id'])
    body = json.loads((Path(root) / CATALOG_ROOT / 'bodies' / identifier(configuration['body_id'])
                       / 'body.json').read_bytes())
    inputs = deepcopy((body.get('hardware') or {}).get('inputs'))
    if inputs is not None and inputs['kind'] == 'exr2':
        inputs['settings'] = (configuration.get('preset') or {}).get('settings')
    configuration['inputs'] = inputs
    return configuration


def resolve(configuration_id, *, overlays=(), private_overlays=(), firmware_id=None, root=ROOT):
    root = Path(root).resolve()
    path = root / CONFIGURATION_ROOT / identifier(configuration_id) / 'run.json'
    configuration = document(path, root=root)
    if configuration['id'] != configuration_id or configuration['schema'] != 1:
        raise ValueError('Run configuration identity or schema differs')
    if firmware_id is not None and configuration['firmware_id'] != firmware_id:
        raise ValueError('Run configuration differs from the registered firmware')
    configuration = _resolved(configuration, root)
    preset = deepcopy(configuration.get('preset') or {})
    paths = [path]
    selected = [(item, False) for item in (*configuration['overlays'], *overlays)]
    selected += [(item, True) for item in private_overlays]
    identities = set()
    display_frame_ticks = None
    for item, private in selected:
        if item in identities:
            raise ValueError('Run overlay is selected more than once: ' + item)
        identities.add(item)
        opath = overlay_path(item, root=root, private=private)
        value = overlay(item, root=root, private=private)
        if value['configuration_id'] != configuration_id:
            raise ValueError('Run overlay targets a different configuration')
        paths.append(opath)
        change = value['change']
        kind = change['kind']
        if kind == 'preset':
            update = deepcopy(change['preset'])
            options = preset.setdefault('factory_options', {})
            for name in update.get('clear_options', []):
                options.pop(name, None)
            options.update(update.pop('factory_options'))
            preset.update(update)
        elif kind == 'usb_connection':
            preset['usb_connected'] = change['connected']
        elif kind == 'display_timing':
            if display_frame_ticks is not None:
                raise ValueError('Run overlays change the display period more than once')
            display_frame_ticks = number(change['frame_ticks'], positive=True, bits=64)
        elif kind in ('start', 'execution', 'purpose', 'browser_camera'):
            preset[kind] = deepcopy(change[kind])
        else:
            raise ValueError('Unsupported run overlay change: ' + kind)
    if display_frame_ticks is not None:
        if 'factory_options' not in preset:
            raise ValueError('Run display timing requires a device preset')
        preset['factory_options']['display_frame_ticks'] = display_frame_ticks
    return RunSelection(configuration, preset, tuple(paths), root)
