"""Typed native-prepared run configurations and explicit host file inputs."""
from dataclasses import dataclass
from copy import deepcopy
import json
from pathlib import Path
import re
from typing import Mapping, Sequence, cast
from types import MappingProxyType

from fujimod.emulator._catalog_types import ResolvedConfiguration
from tools import catalog_records

ROOT = Path(__file__).resolve().parents[2]
KINDS = frozenset('BootControls KernelInterrupts NandController FujiDecompressor LoaderMemoryDMA ImageScaler ImageCombination RawConversionRegisters '
    'SerialAudioDMA PowerDevices USBControl SerialAudioControlRegisters SerialAudioTransferControlRegisters SerialAudioTransmitSink SerialAudioReceiveSource PulseOutputs LensHomingFixture LensEndpoint SPI2Serial SPI1SerialBus WordStabilizer '
    'ControlBus SecondaryControlBus FE80Control InputProcessingControl InputAuxiliaryControl '
    'ProducerControl ImageParameterControl ImageWorkControl FaceAnalysisControl AFExtractionControl '
    'MixedWidthLensController ThreeByteLensController ThreeByteDCZoomLensController PulseInputCapture BankedLensController QuadratureCounters LensBridge '
    'AfsFrameSource HDMISink HDMIStartup OutputControl GraphicsAccelerator DisplayScanout DisplayTiming '
    'DisplayFormatter JPEGEncodeControl JPEGDecodeControl AvcCodecControl ImageTransferControl SDCardController SataHost '
    'WiFiSDIOController PrefilterControl RawStatisticsControl X70StillISPControl ImageWarpControl '
    'ApproximateJPEGEncodeControl X70SensorCaptureDMA SensorSource StillProcessor MemoryReadback LensRegisterMotor PulseTimerControl WindowAnalysisControl'.split())
CONSTRUCTOR_PARAMETERS = {
    'SPI2Serial': {'base', 'transports', 'selection', 'endpoint_id', 'transfer_ticks'},
    'SensorSource': {'width', 'height', 'period_ticks', 'dma_ticks', 'input_clock'},
    'StillProcessor': {'completion_ticks'},
    'MemoryReadback': {'completion_ticks'},
}


# SoC memory regions the emulator names when it places caller state (EXR II ids).
SYSTEM_SRAM_REGION = 'system-sram'
VECTOR_SRAM_REGION = 'secondary-core-sram'


class ProfileError(ValueError):
    pass


def number(value, *, positive=False, bits=32):
    if type(value) is int:
        result = value
    elif isinstance(value, str) and re.fullmatch(r'0x[0-9a-fA-F]+|[0-9]+', value):
        result = int(value, 16 if value.startswith('0x') else 10)
    else:
        raise ProfileError(f'Invalid profile integer: {value!r}')
    if bits not in (32, 64) or not (int(positive) <= result < 2**bits):
        raise ProfileError(f'Profile integer out of range: {value!r}')
    return result


def freeze(value):
    if isinstance(value, dict):
        return MappingProxyType({key: freeze(item) for key, item in value.items()})
    if isinstance(value, list):
        return tuple(freeze(item) for item in value)
    return value


def thaw(value):
    if isinstance(value, (dict, MappingProxyType)):
        return {key: thaw(item) for key, item in value.items()}
    if isinstance(value, tuple):
        return [thaw(item) for item in value]
    return value


def relative_path(root, value):
    if not isinstance(value, str) or not value or Path(value).is_absolute() or '..' in Path(value).parts:
        raise ProfileError(f'Expected repository-relative profile path: {value!r}')
    result = (root / value).resolve()
    if not result.is_relative_to(root.resolve()):
        tools_root = root / '.tools'
        if not (Path(value).parts[0] == '.tools' and tools_root.is_symlink()
                and result.is_relative_to(tools_root.resolve())):
            raise ProfileError(f'Profile path escapes repository: {value!r}')
    return result


def checked_bytes(root, ref):
    """Read a referenced file within its selected root and declared byte count."""
    if not isinstance(ref, dict) or not isinstance(ref.get('path'), str):
        raise ProfileError('File reference requires a path')
    value = ref.get('path')
    path = relative_path(root, value)
    try:
        data = path.read_bytes()
    except OSError as exc:
        raise ProfileError(f'Cannot read profile input {path}: {exc}') from exc
    if 'size' in ref and len(data) != number(ref['size'], positive=True):
        raise ProfileError(f'Profile input size mismatch: {ref["path"]}')
    return data


def document(data, role):
    try:
        value = json.loads(data)
    except (ValueError, UnicodeError) as exc:
        raise ProfileError(f'Invalid {role} JSON') from exc
    if not isinstance(value, dict) or type(value.get('schema')) is not int or value['schema'] != 1:
        raise ProfileError(f'Unsupported {role} schema')
    return value


def apply_model_choice(board, node, model):
    """Replace one node, inserting its declared peers before its construction."""
    if (not isinstance(model,dict) or not {'kind','refs'} <= set(model)
            or set(model)-{'kind','refs','dependencies','replaces'}):
        raise ProfileError('Model choice requires its kind and references')
    dependencies=model.get('dependencies',[])
    if (not isinstance(dependencies,list) or any(not isinstance(peer,dict)
            or set(peer)!={'name','kind','refs'} for peer in dependencies)):
        raise ProfileError('Model dependencies require names, kinds and references')
    replaces = model.get('replaces', [])
    names = {peer['name'] for peer in board['devices']}
    if (not isinstance(replaces, list) or len(replaces) != len(set(replaces))
            or node['name'] in replaces or any(name not in names for name in replaces)):
        raise ProfileError('Model replacement must absorb existing peer nodes')
    board['devices'][:] = [peer for peer in board['devices'] if peer['name'] not in replaces]
    for order in ('construction_order', 'attachment_order'):
        board[order][:] = [name for name in board[order] if name not in replaces]
    node.update(kind=model['kind'],refs=deepcopy(model['refs']))
    peers=deepcopy(dependencies)
    for peer in peers:
        peer['boot_entries']=list(node.get('boot_entries',['rom','loader']))
    index=board['devices'].index(node)
    board['devices'][index:index]=peers
    for key in ('construction_order','attachment_order'):
        index=board[key].index(node['name'])
        board[key][index:index]=[peer['name'] for peer in peers]


def validate_graph(board):
    nodes = board.get('devices')
    if not isinstance(nodes, list) or not nodes:
        raise ProfileError('Board requires a device graph')
    names = [n.get('name') for n in nodes if isinstance(n, dict)]
    if len(names) != len(nodes) or any(not isinstance(n, str) or not re.fullmatch('[a-z][a-z0-9_]*', n) for n in names) or len(names) != len(set(names)):
        raise ProfileError('Device names must be unique safe identifiers')
    for node in nodes:
        if node.get('kind') not in KINDS:
            raise ProfileError(f'Unsupported model kind: {node.get("kind")}')
        parameters = node.get('parameters', {})
        if (not isinstance(parameters, dict) or not isinstance(node.get('refs', {}), dict) or
                any(not isinstance(key, str) or not key.isidentifier() for key in parameters) or
                set(parameters) & set(node.get('refs', {}))):
            raise ProfileError(f'Invalid device constructor parameters: {node["name"]}')
        contract = CONSTRUCTOR_PARAMETERS.get(node['kind'], set())
        if ((parameters or node['kind'] == 'SensorSource') and set(parameters) != contract):
            raise ProfileError(f'Undeclared device constructor contract: {node["name"]}')
        if node['kind'] == 'SensorSource' and parameters['input_clock'] not in ('sensor', 'periodic'):
            raise ProfileError(f'Invalid sensor input clock selection: {node["name"]}')
        entries = node.get('boot_entries', ['rom', 'loader'])
        if (not isinstance(entries, list) or not entries or len(entries) != len(set(entries))
                or any(entry not in ('rom', 'loader') for entry in entries)):
            raise ProfileError(f'Invalid device boot entries: {node["name"]}')
        if not isinstance(node.get('refs', {}), dict) or any(ref not in names for ref in node.get('refs', {}).values()):
            raise ProfileError(f'Unknown device reference: {node["name"]}')
    for key in ('construction_order', 'attachment_order'):
        order = board.get(key)
        if not isinstance(order, list) or len(order) != len(names) or set(order) != set(names):
            raise ProfileError(f'{key} must name each device exactly once')
    created = set()
    by_name = {n['name']: n for n in nodes}
    for node in nodes:
        entries = set(node.get('boot_entries', ('rom', 'loader')))
        for reference in node.get('refs', {}).values():
            if not entries <= set(by_name[reference].get('boot_entries', ('rom', 'loader'))):
                raise ProfileError(f'Device dependency absent for boot entry: {node["name"]}')
    for name in board['construction_order']:
        if any(ref not in created for ref in by_name[name].get('refs', {}).values()):
            raise ProfileError(f'Device constructed before dependency: {name}')
        created.add(name)
    for index,node in enumerate(nodes):
        choices=node.get('model_choices')
        if choices is None:continue
        if (not isinstance(choices,dict) or set(choices)!={'option','models'}
                or not isinstance(choices['option'],str) or not re.fullmatch('[a-z][a-z0-9_]*',choices['option'])
                or not isinstance(choices['models'],dict) or not choices['models']):
            raise ProfileError('Invalid model choices: '+node['name'])
        for value,model in choices['models'].items():
            if not isinstance(value,str) or not value:
                raise ProfileError('Model choice requires a named value')
            candidate=deepcopy(board)
            for item in candidate['devices']:item.pop('model_choices',None)
            apply_model_choice(candidate,candidate['devices'][index],model)
            validate_graph(candidate)


@dataclass(frozen=True)
class ProfileInputs:
    """Explicit host-side file selections for one prepared configuration."""

    update: Path
    boot_rom: Path
    nand: Path | None = None
    settings: Path | None = None

    def __post_init__(self):
        for role in ('update', 'boot_rom', 'nand', 'settings'):
            value = getattr(self, role)
            if value is not None and not isinstance(value, Path):
                raise TypeError(f'{role} input must be a pathlib.Path or None')
        for role in ('update', 'boot_rom'):
            if not str(getattr(self, role)):
                raise ValueError(f'{role} input path must be nonempty')


@dataclass(frozen=True)
class ResolvedProfile:
    """Native-prepared, inspectable configuration and separate host inputs."""

    configuration_id: str
    body_id: str
    firmware_id: str
    resolved: ResolvedConfiguration
    prepared: Mapping[str, object]
    inputs: ProfileInputs
    overlays: tuple[str, ...] = ()

    @property
    def quantum(self):
        return cast(int, self.prepared['quantum'])

    @property
    def execution(self):
        return cast(Mapping[str, object], self.prepared['execution'])

    @property
    def devices(self):
        return cast(Mapping[str, object], self.prepared['devices'])

    @property
    def scene(self):
        return cast(Mapping[str, object], self.prepared['scene'])

    @property
    def soc(self) -> Mapping[str, object]:
        return cast(Mapping[str, object], self.resolved['reference']['soc'])

    @property
    def architecture(self) -> str:
        return cast(str, self.soc['architecture'])

    @property
    def cpu_model(self) -> str:
        models = {processor['model'] for processor in self.soc['processors']}
        if len(models) != 1:
            raise ProfileError('SoC processors must share one model')
        return models.pop()

    def _memory_region(self, kind, region_id=None):
        regions = [region for region in self.soc['memory_regions']
                   if region['kind'] == kind and (region_id is None or region['id'] == region_id)]
        if len(regions) != 1:
            raise ProfileError(f'SoC must declare exactly one {kind} memory region')
        return regions[0]

    @property
    def cores(self) -> int:
        return len(self.soc['processors'])

    @property
    def cbar(self) -> int | None:
        """Configuration base address of an application (Cortex-A) SoC, when declared."""
        for processor in self.soc.get('processors') or ():
            state = processor.get('aprofile') or {}
            if state.get('kind') == 'armv7a':
                return number(state['configuration_base'])
        return None

    @property
    def ram_size(self) -> int:
        configuration = self.resolved.get('configuration', {})
        address_space = configuration.get('dram_address_space')
        if address_space is not None:
            return number(address_space['limit_bytes'], positive=True)
        return number(self.resolved['reference']['body']['dram_bytes'], positive=True)

    @property
    def rom_address(self) -> int:
        return number(self._memory_region('rom')['base'])

    @property
    def rom_size(self) -> int:
        return number(self._memory_region('rom')['size']['bytes'], positive=True)

    @property
    def sram_address(self) -> int:
        return number(self._memory_region('sram', SYSTEM_SRAM_REGION)['base'])

    @property
    def sram_size(self) -> int:
        return number(self._memory_region('sram', SYSTEM_SRAM_REGION)['size']['bytes'], positive=True)

    @property
    def dram_alias(self) -> int:
        """Bus address of the body DRAM window mapped at physical zero."""
        aliases = [m['address'] for m in self.execution['dma_mappings']
                   if m['physical'] == 0 and m['size'] == self.ram_size]
        if len(aliases) != 1:
            raise ProfileError('SoC must alias body DRAM exactly once')
        return aliases[0]

    @property
    def vector_aliases(self) -> tuple[int, ...]:
        """Bus addresses of the vector SRAM window and its aliases."""
        base = self._memory_region('sram', VECTOR_SRAM_REGION)['base']
        return tuple(sorted({m['address'] for m in self.execution['dma_mappings'] if m['physical'] == base}))

    @property
    def interrupt_bases(self) -> tuple[int, ...]:
        """Register bases of each core's interrupt controller, in core order."""
        blocks = sorted((b for b in self.soc['blocks'] if b['kind'] == 'interrupt-controller'),
                        key=lambda block: block['processor_core_id'])
        return tuple(number(block['base']) for block in blocks)

    @property
    def rom_sha256(self) -> str:
        return cast(str, self.resolved['reference']['firmware']['boot_rom']['content']['sha256'])

    @property
    def update_sha256(self) -> str:
        return cast(str, self.resolved['reference']['firmware']['update']['sha256'])

    @property
    def sections(self) -> tuple[Mapping[str, object], ...]:
        """Installed image sections declared by the native firmware installation."""
        return cast(tuple[Mapping[str, object], ...],
                    self.resolved['reference']['firmware']['installation']['image_sections'])

    @property
    def entry_labels(self) -> dict[int, str]:
        labels = self.resolved['reference']['firmware']['installation']['entry_labels']
        return {number(address): label for address, label in labels.items()}

    def __deepcopy__(self, memo):
        memo[id(self)] = self
        return self

    def camera_directory(self):
        """The catalog directory of the camera this run's power-on settings
        name (the resolved inputs' `settings.camera`), or None when it names none."""
        camera = ((self.resolved.get('inputs') or {}).get('settings') or {}).get('camera')
        if camera is None:
            return None
        return catalog_records.body_directory(self.resolved['configuration']['body_id']) / 'cameras' / camera

    def open_board(self, *, clock_seconds_2000=None, preferred_languages=()):
        """Open this prepared run using its explicit host file selections."""
        from fujimod.emulator.board import Board

        return Board.from_inputs(
            configuration_id=self.configuration_id,
            overlays=self.overlays,
            update=self.inputs.update,
            boot_rom=self.inputs.boot_rom,
            nand=self.inputs.nand,
            settings=self.inputs.settings,
            clock_seconds_2000=clock_seconds_2000,
            preferred_languages=preferred_languages,
            camera=self.camera_directory(),
        )


def _json_object(value, role):
    if not isinstance(value, dict) or any(type(key) is not str for key in value):
        raise ProfileError(f'Native {role} must be a JSON object')
    return value


def _prepared_configuration(configuration_id, overlays):
    if (type(configuration_id) is not str
            or not re.fullmatch(r'[a-z0-9]+(?:-[a-z0-9]+)*', configuration_id)):
        raise ProfileError('configuration_id must be a stable lowercase identifier')
    try:
        from fujimod._native import emulator as native_emulator
        from fujimod._native.emulator import NativeError
        raw = native_emulator.prepare_configuration(configuration_id, list(overlays))
        if type(raw) is not str:
            raise ProfileError('Native configuration preparation must return JSON text')
        value = _json_object(json.loads(raw), 'prepared configuration')
    except ProfileError:
        raise
    except (NativeError, AttributeError, TypeError, ValueError, OSError) as exc:
        raise ProfileError(f'Cannot prepare configuration {configuration_id}: {exc}') from exc

    required = {
        'schema', 'configuration_id', 'body_id', 'firmware_id', 'resolved',
        'overlays', 'quantum', 'execution', 'devices', 'scene', 'inputs',
    }
    if set(value) != required:
        raise ProfileError('Native prepared configuration fields differ from its contract')
    if type(value['schema']) is not int or value['schema'] != 1:
        raise ProfileError('Unsupported native prepared configuration schema')
    if value['configuration_id'] != configuration_id:
        raise ProfileError('Native configuration identity differs from the selection')
    if (not isinstance(value['overlays'], list)
            or any(type(item) is not str for item in value['overlays'])):
        raise ProfileError('Native preparation returned invalid overlay identities')
    if any(type(value[key]) is not str or not value[key]
           for key in ('body_id', 'firmware_id')):
        raise ProfileError('Native prepared configuration has invalid reference identities')
    if type(value['quantum']) is not int or value['quantum'] < 1:
        raise ProfileError('Native prepared configuration has an invalid quantum')
    for role in ('execution', 'devices', 'scene', 'inputs'):
        _json_object(value[role], f'prepared {role}')

    resolved = _json_object(value['resolved'], 'resolved configuration')
    if set(resolved) - {'inputs'} != {'configuration', 'reference', 'start'}:
        raise ProfileError('Resolved configuration fields differ from the catalog contract')
    configuration = _json_object(resolved['configuration'], 'run configuration')
    reference = _json_object(resolved['reference'], 'resolved reference')
    if configuration.get('id') != configuration_id:
        raise ProfileError('Resolved run configuration identity differs from selection')
    configured_overlays = configuration.get('overlays')
    if (not isinstance(configured_overlays, list)
            or any(type(item) is not str for item in configured_overlays)
            or configured_overlays != value['overlays']
            or any(item not in configured_overlays for item in overlays)):
        raise ProfileError('Resolved run configuration does not contain every selected overlay')
    if configuration.get('body_id') != value['body_id'] or configuration.get('firmware_id') != value['firmware_id']:
        raise ProfileError('Resolved run configuration identities differ from preparation')
    expected = {'soc', 'body', 'firmware', 'parts', 'physical_controls', 'control_ids', 'first_start', 'bulk',
                'settings', 'flash', 'state', 'restart', 'card_files', 'ui_scene_names'}
    missing = expected - set(reference)
    unexpected = set(reference) - expected - {'ui_event_codes', 'ui_setting_names', 'execution',
                                              'rec_readiness', 'application_startup'}
    if missing or unexpected:
        raise ProfileError('Resolved reference fields differ from the catalog contract: '
                           f'missing {sorted(missing)}, unexpected {sorted(unexpected)}')
    body = _json_object(reference['body'], 'body reference')
    firmware = _json_object(reference['firmware'], 'firmware reference')
    soc = _json_object(reference['soc'], 'SoC reference')
    if (body.get('id') != value['body_id'] or firmware.get('id') != value['firmware_id']
            or firmware.get('body_id') != value['body_id'] or soc.get('id') != body.get('soc_id')):
        raise ProfileError('Resolved hardware identities are inconsistent')

    inputs = _json_object(value['inputs'], 'prepared inputs')
    firmware_update = firmware.get('update')
    firmware_rom = firmware.get('boot_rom')
    installation = firmware.get('installation')
    if not isinstance(firmware_update, dict) or not isinstance(firmware_rom, dict) or not isinstance(installation, dict):
        raise ProfileError('Resolved firmware lacks update, boot ROM, or installation identities')
    update_input = _json_object(inputs.get('update'), 'update identity')
    rom_input = _json_object(inputs.get('boot_rom'), 'boot ROM input')
    rom_content = _json_object(rom_input.get('content'), 'boot ROM content identity')
    if update_input != firmware_update or rom_content != firmware_rom.get('content'):
        raise ProfileError('Prepared file identities differ from the selected firmware')
    if rom_input.get('address') != firmware_rom.get('address'):
        raise ProfileError('Prepared boot ROM address differs from the selected firmware')
    if inputs.get('flash_offset') != installation.get('flash_offset'):
        raise ProfileError('Prepared flash offset differs from the selected firmware')
    # The browser checks the native prepared document against its bundled catalog.
    prepared = freeze(value)
    if soc.get('id') == 'exr2' and installation.get('image_sections'):
        from tools import firmware_registry
        from tools.emulator.prepare.exr2_entry_facts import derive, record
        facts = derive(firmware_registry.load(firmware['id']), record(firmware))
        if facts['flash_dat_bias'] != installation.get('flash_offset'):
            raise ProfileError('Prepared flash offset differs from the update load map')
        installation.update(entry_labels=facts['entry_labels'],
                            loader_validation=facts['loader_validation'])

    return cast(ResolvedConfiguration, freeze(resolved)), prepared


def resolve(configuration_id, *, inputs, overlays: Sequence[str] = (), expected_firmware_id=None):
    """Resolve one run-configuration through the native catalog and preparation path."""
    if not isinstance(inputs, ProfileInputs):
        raise TypeError('inputs must be explicit ProfileInputs')
    if isinstance(overlays, (str, bytes)) or not isinstance(overlays, Sequence):
        raise TypeError('overlays must be a sequence of stable IDs')
    selected_overlays = tuple(overlays)
    if (any(type(item) is not str or not re.fullmatch(r'[a-z0-9]+(?:-[a-z0-9]+)*', item)
            for item in selected_overlays)
            or len(selected_overlays) != len(set(selected_overlays))):
        raise ValueError('overlays must contain unique stable lowercase IDs')
    try:
        resolved, prepared = _prepared_configuration(configuration_id, selected_overlays)
        firmware_id = prepared['firmware_id']
        if expected_firmware_id is not None and expected_firmware_id != firmware_id:
            raise ProfileError('Selected configuration differs from the registered firmware identity')
        return ResolvedProfile(configuration_id, prepared['body_id'], firmware_id,
                               resolved, prepared, inputs, selected_overlays)
    except ProfileError:
        raise
    except (KeyError, TypeError, ValueError) as exc:
        raise ProfileError(f'Incomplete or malformed native configuration: {exc}') from exc


def construction_state(options):
    """Observe constructor choices without publishing a reconstruction format."""
    result = dict(options)
    selected = result.get('firmware_profile')
    from tools.emulator.prepare.firmware_profile import ResolvedProfile as RegisteredProfile
    if isinstance(selected, ResolvedProfile):
        result['firmware_profile'] = dict(configuration_id=selected.configuration_id,
            body_id=selected.body_id, firmware_id=selected.firmware_id)
    elif isinstance(selected, RegisteredProfile):
        result['firmware_profile'] = dict(firmware_id=selected.firmware_id,
            profile_file=None if selected.profile_file is None
                else str(Path(selected.profile_file).resolve().relative_to(Path(selected.root).resolve())))
    return result
