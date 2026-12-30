"""Checked reference facts projected into the host factory's constructor grammar.

This is an execution provider, independent of migration inventory. Profiles are
selected inside canonical identity records; no retired role-document path is
resolved.
"""
from __future__ import annotations

from copy import deepcopy
from dataclasses import dataclass
import json
from pathlib import Path

from tools import catalog_records, prepared_inputs, stock_facts
from tools.catalog_records import join_blocks

from . import catalog_blocks
from .run_configuration import ROOT, document, identifier

_MAILBOX_OUTPUTS = ('request', 'control', 'reply', 'status', 'fault')


def encoded(value):
    return json.dumps(value, sort_keys=True, separators=(',', ':')).encode()


@dataclass(frozen=True)
class ReferenceParts:
    parts: dict
    raw: dict[str, bytes]
    refs: dict[str, str]
    rom: dict


_FIRMWARE_PATHS = {}


def _firmware_paths(root):
    """Firmware identities and their records under one catalog root, read once."""
    key = str(root)
    found = _FIRMWARE_PATHS.get(key)
    if found is None:
        found = {}
        for path in sorted((catalog_records.catalog_root(root) / 'firmware').glob('*/*/firmware.json')):
            # The directory version is intentionally independent of the ID.
            value = json.loads(prepared_inputs.read_bytes(path))
            found.setdefault(value.get('id'), []).append(str(path.relative_to(root)))
        _FIRMWARE_PATHS[key] = found
    return found


class _Catalog:
    def __init__(self, root):
        self.root = Path(root).resolve()
        self.cache = {}
        self.sources = []
        self.published = stock_facts.selected()
        self.annotations = {}
        if self.published is None:
            self.annotations = self.read(
                catalog_records.annotations_path(self.root).relative_to(self.root).as_posix())['records']

    def read(self, relative):
        if relative not in self.cache:
            path = self.root / relative
            self.cache[relative] = document(path, root=self.root)
            self.sources.append(relative)
        return deepcopy(self.cache[relative])

    def record(self, kind, identity):
        identity = identifier(identity)
        if kind == 'firmware':
            matches = _firmware_paths(self.root).get(identity, [])
            if len(matches) != 1:
                raise ValueError('Firmware identity must resolve exactly once: ' + identity)
            relative = matches[0]
        else:
            relative = catalog_records.record_relative(kind, identity)
        value = self.read(relative)
        if kind == 'soc':
            value = join_blocks(self.root / relative, value)
        if value['id'] != identity or value['schema'] != 1:
            raise ValueError('Reference record identity or version differs')
        return value, relative

    def _published_inputs(self, firmware_id):
        """Published facts keep a firmware's inputs in its own file, without the notes on them."""
        path = self.published / identifier(firmware_id) / stock_facts.EMULATOR_INPUTS
        if str(path) not in self.cache and path.is_file():
            self.cache[str(path)] = json.loads(prepared_inputs.read_bytes(path))
            self.annotations.update(self.cache[str(path)]['records'])

    def notes(self, kind, identity, profile=None):
        subject = dict(kind=kind, id=identity)
        if profile is not None:
            subject['profile_id'] = profile
        if self.published is not None:
            self._published_inputs(identity)
        matches = [row for row in self.annotations.values() if row['subject'] == subject]
        if len(matches) > 1:
            raise ValueError('Ambiguous reference annotations for ' + identity)
        return deepcopy(matches[0]) if matches else {}


def _board(record):
    """The body's one hardware description; a body without one models only its parts."""
    return deepcopy((record.get('hardware') or {}).get('board') or {})


# Emulation choices belong to the processor-emulation document, not the
# hardware record; they are projected into the same run facts readers use.
_EMULATION_FIELDS = ('cpu_model', 'engines', 'instructions_per_tick',
                     'pmu_cycles_per_tick',
                     'board_ticks_per_second', 'mmu', 'limits', 'runtime_abi',
                     'discovery_mmio', 'private_mmio')


def _notes(target, annotation):
    """Restore qualifications only at existing fields, never create behavior."""
    for pointer, value in annotation.get('notes', {}).items():
        steps = pointer.removeprefix('/').split('/')
        parent = target
        for step in steps[:-1]:
            if isinstance(parent, list):
                parent = parent[int(step)] if step.isdecimal() and int(step) < len(parent) else None
            else:
                parent = parent.get(step) if isinstance(parent, dict) else None
            if parent is None:
                break
        key = steps[-1]
        if key not in {'basis', 'limits', 'evidence'}:
            continue
        if isinstance(parent, dict):
            # Provenance may supply prose/file locations, never numeric facts.
            parent[key] = deepcopy(value)
        elif isinstance(parent, list) and key.isdecimal() and int(key) < len(parent):
            parent[int(key)] = deepcopy(value)
    if annotation.get('reset_checks') and 'reset_release' in target:
        target['reset_release']['checks'] = annotation['reset_checks']


def _soc(catalog, record, annotation):
    result = deepcopy(record.get('hardware') or {})
    emulation = catalog.read(catalog_records.processor_emulation_relative(record['id']))
    if emulation.get('id') != record['id'] or emulation.get('schema') != 1:
        raise ValueError('Processor emulation identity or version differs')
    for key in _EMULATION_FIELDS:
        if key in emulation:
            result[key] = deepcopy(emulation[key])
    result.update(schema=1, id=record['id'], architecture=record['architecture'])
    result['processors'] = deepcopy(record['processors'])
    result['blocks'] = deepcopy(record['blocks'])
    if record.get('clocks'):
        result['clocks'] = deepcopy(record['clocks'])
    result['memory_regions'] = deepcopy(record['memory_regions'])
    regions = {row['id']: row for row in record['memory_regions']}
    for region_id, prefix in [('boot-rom', 'rom'), ('system-sram', 'sram'),
                              ('boot-sram', 'boot_sram')]:
        if region_id in regions:
            result[prefix + '_address'] = regions[region_id]['base']
            result[prefix + '_size'] = regions[region_id]['size']['bytes']
    mappings = record.get('mappings') or ()
    aliases = [row['address'] for row in mappings
               if row['physical'] == 0 and row['address'] != 0]
    if aliases:
        if len(set(aliases)) != 1:
            raise ValueError('Ambiguous DRAM alias')
        result['dram_alias'] = hex(aliases[0])
    vectors = sorted({row['address'] for row in mappings
                      if row['physical'] == regions.get('secondary-core-sram', {}).get('base')
                      and 'boot-rom' in regions and row['address'] < regions['boot-rom']['base']})
    if vectors:
        result['vector_aliases'] = vectors
    caches = {json.dumps(row['rprofile'].get('data_cache'), sort_keys=True)
              for row in record['processors'] if row.get('rprofile')}
    if len(caches) > 1:
        raise ValueError('R-profile processors declare different data caches')
    if caches and (cache := json.loads(caches.pop())):
        result['data_cache'] = cache
    clocks = {clock['id']: clock['frequency_hz'] for clock in record.get('clocks') or ()}
    cores = [core for core in record['processors'] if core['model'] != 'cortex-m4']
    states = [core['aprofile'] for core in cores if core.get('aprofile')]
    if states:
        result['cores'] = len(cores)
        armv7a = next((state for state in states if state['kind'] == 'armv7a'), None)
        armv8a = next((state for state in states if state['kind'] == 'armv8a'), None)
        if armv7a is not None:
            result['cbar'] = armv7a['configuration_base']
            result['cache_geometry'] = {**armv7a['caches'], 'basis': result.pop('cache_basis', None)}
        if armv8a is not None:
            result['counter_hz'] = clocks[armv8a['counter_clock_id']]
            result['pmu_hz'] = clocks[armv8a['pmu_clock_id']]
            result['physical_timer_irq'] = armv8a['physical_timer_irq']
            result['virtual_timer_irq'] = armv8a['virtual_timer_irq']
            result['reset_system'] = {'MIDR_EL1': armv8a['midr_el1']}
            result['affinities'] = [core['aprofile']['affinity'] for core in cores]
        blocks = {block['id']: block for block in record['blocks']}
        controller = next((block for block in record['blocks']
                           if (block.get('device') or {}).get('model') == 'gic_v3'), None)
        if controller:
            device = controller['device']
            result['gic'] = {
                'distributor': controller['base'],
                'redistributor': blocks[device['redistributor_block_id']]['base'],
                'stride': device['redistributor_stride'], 'lines': device['lines'],
            }
        result['mmio'] = catalog_blocks.mmio(record)
        companion = next((core for core in record['processors']
                          if core['model'] == 'cortex-m4'), None)
        if companion:
            mailbox = next((block for block in record['blocks']
                            if {row['output'] for row in block.get('interrupts') or ()}
                            == set(_MAILBOX_OUTPUTS)), None)
            if mailbox is None:
                raise ValueError('Companion processor has no declared mailbox block')
            lines = {row['output']: row['line'] for row in mailbox['interrupts']
                     if row.get('core', companion['id']) == companion['id']}
            if set(lines) != set(_MAILBOX_OUTPUTS):
                raise ValueError('Companion mailbox lines do not all target the companion processor')
            result['companion'] = {
                'model': 'Cortex-M4', 'processor': record['processors'].index(companion),
                'clock_hz': clocks[companion['clock_id']],
                'vector_base': companion['mprofile']['vector_base'],
                'mailbox': {name: lines[name] for name in _MAILBOX_OUTPUTS},
                'mmio': catalog_blocks.mmio(record, companion['id']),
                'mappings': [dict(address=row['address'], physical=row['physical'],
                                  size=row['size']['bytes'], permissions=row['permissions'])
                             for row in mappings if row['core'] == companion['id']],
            }
    _notes(result, annotation)
    rom = annotation.get('input_assets', {}).get('boot_rom')
    if rom is not None:
        if rom['file_offset'] != 0:
            raise ValueError('Boot ROM input must select the complete declared image')
        result['boot_rom']['path'] = rom['path']
    return result


def _irq(value):
    return {'Core': value} if value is not None else None


def _serial_options(route):
    return dict(base=route['controller_address'], transports=route['formats'],
                selection=route['selection'], transfer_ticks=route['transfer_ticks'], queue=route['queue'])


def _endpoint(catalog, identity):
    record, _ = catalog.record('part', identity)
    model = record['model']
    if model['kind'] == 'microcontroller':
        status = model.get('status_register')
        if type(status) is not int or not 0 <= status < 128:
            raise ValueError('Serial MCU endpoint requires one byte-addressed status register')
        return dict(kind='registers', options=dict(registers=[[status, 0]], readable=True,
                    status_registers=[status], clock=None))
    if model['kind'] == 'display-panel':
        return dict(kind='panel', options=dict(used_mask=model['used_mask']))
    if model['kind'] != 'peripheral':
        raise ValueError('Serial endpoint requires a peripheral part: ' + identity)
    options = deepcopy(model['interface'])
    kind = options.pop('kind')
    if kind == 'stabilizer':
        for command in options['commands']:
            operation = command.pop('operation')
            command['kind'] = ({'ram_write': {'bank': operation['bank']}}
                               if operation['kind'] == 'ram_write' else operation['kind'])
    return dict(kind=kind, options=options)


def _part(catalog, identity):
    record, _ = catalog.record('part', identity)
    model, attachment = record['model'], record['attachment']
    result = dict(schema=1, name=attachment.get('label'), pulse=attachment.get('pulse'),
                  irqs=[_irq(row) for row in attachment.get('interrupts', [])],
                  completion=[_irq(row) for row in attachment.get('completion_interrupts', [])],
                  gpio_irqs=[{**row, 'outputs': [_irq(irq) for irq in row['outputs']]}
                             for row in attachment.get('gpio_interrupts', [])], bridge=None, spi1=None, spi2=None, spi2_routes=[])
    bridge = attachment.get('position_bridge')
    if bridge:
        result['bridge'] = dict(options={k: v for k, v in bridge.items() if k != 'clock_interrupt'},
                                clock_irq=_irq(bridge['clock_interrupt']))
    routes = attachment.get('serial_routes', [])
    result['routes'] = [dict(options=_serial_options(row), endpoint=_endpoint(catalog, row['endpoint_part_id']))
                        for row in routes if row['endpoint_part_id'] == identity and model['kind'] != 'lens-mechanism']
    own = [row for row in routes if row['endpoint_part_id'] == identity]
    other = [row for row in routes if row['endpoint_part_id'] != identity]
    if own:
        result['spi2'] = _serial_options(own[0])
    if own:
        extra = [row for row in other if row['controller_address'] == own[0]['controller_address']]
        result['spi2_routes'] = [dict(options=_serial_options(row),
            endpoint=_endpoint(catalog, row['endpoint_part_id'])) for row in extra]
        other = [row for row in other if row['controller_address'] != own[0]['controller_address']]
    if other:
        if len(other) != 1:
            raise ValueError('Lens SPI1 route must select exactly one endpoint')
        result['spi1'] = dict(options=_serial_options(other[0]), endpoint=_endpoint(catalog, other[0]['endpoint_part_id']))
    if model['kind'] == 'lens-mechanism':
        protocol = dict(kind=model['protocol'].replace('-', '_'))
        clocks = model.get('clock_modes')
        if clocks:
            protocol['clock'] = clocks if model['protocol'] == 'banked' else clocks[0]
        if model['protocol'] == 'banked':
            protocol.update(positive_direction_high=model['direction_high'], stop_response=model['stop_response'])
        if 'period_ticks' in model:
            protocol['period_ticks'] = model['period_ticks']
        motors = deepcopy(model['motors'])
        for index, motor in enumerate(motors):
            motor['counters'] = [{key: value for key, value in counter.items() if key != 'motor'}
                                 for counter in model.get('motor_counters', []) if counter['motor'] == index]
            if motor.get('home'):
                motor['home']['pin'] = attachment['motor_home_pins'][index]
        encoder = deepcopy(model.get('encoder'))
        if encoder:
            if encoder.get('phase_ticks') is not None or encoder.get('rest_phase') not in (None, 0):
                raise ValueError('Native lens assembly does not support an externally phased encoder')
            encoder = dict(steps_per_phase=encoder['steps_per_phase'], pins=attachment['encoder_pins'])
        zoom = deepcopy(model.get('zoom'))
        if zoom:
            zoom['travel_limits'] = [zoom.pop('minimum_position'), zoom.pop('maximum_position')]
            zoom.pop('pulse_ticks', None)
            zoom.update({key: value for key, value in attachment['zoom'].items() if key != 'home_pin'})
            if zoom.get('home'):
                zoom['home']['pin'] = attachment['zoom']['home_pin']
        result['lens'] = dict(protocol=protocol, motors=motors, encoder=encoder, zoom=zoom)
    elif model['kind'] == 'contact-actuator':
        result['options'] = dict(drive=attachment['drive_pins'], contacts=attachment['contact_pins'],
                                 positions=model['positions'], settle_ticks=model['settle_ticks'],
                                 initial_position=attachment['initial_position'])
    _notes(result, catalog.notes('part', identity))
    return result


def _embedded(identity, data):
    return dict(id=identity, data=data)


def projected_bytes(reference):
    """Encode an in-memory factory projection; references never name role files."""
    return encoded(reference['data'])


# Bodies whose declared lens mount this launcher attaches. The X-T3 declares one too, but with its lens attached
# here X-T3 5.11 shows a black screen with only the battery icon after 1.5G instructions, where it shows the
# shooting screen without it (2026-11-29); it stays off until that is understood. The X-E4 declares one too. With
# the mount attached its boot reaches REC and the Q menu opens (after the X-T4 sensor exposure law left its
# still-develop declaration), and the register page the capture path reads past the filter engine is now the
# modeled KB engine (the body's `xp4_kb_engine` input): the firmware's own driver waits on that page's status
# bits, latches a start through its control word and takes a completion on its line. With it modeled the capture
# runs past the previous unmapped read, reaches the shutter release and still saves no picture before the
# walkthrough's JPEG timeout (frame 392, 10.79G instructions); the mount stays off until that next stop is
# located, because four of the five recorded stock features fail with it on and stock drops from 5 of 10 to 1.
XP4_LENS_BODIES = frozenset({'xt4'})


def _xp4_lens_link(catalog, record, soc, lens_bodies=XP4_LENS_BODIES, lens_part_id=None):
    """The body's X-mount lens link from its lens mount, connections and lens part, as FujiMod's XP4 board
    assembly builds it (`xp4_lens_link`): the lens on the mount's serial controller, its detect, supply, sense
    and ready pads, and the ready interrupt. None for a body without a lens mount, or for a body outside
    `lens_bodies` (the bodies `resolve_parts` attaches by default). `lens_part_id` fits another lens part in
    place of the body's own."""
    mount = (record.get('hardware') or {}).get('xp4_lens_mount')
    if mount is None or record['id'] not in lens_bodies:
        return None
    block = next((row for row in soc['blocks'] if row['id'] == mount['controller_id']), None)
    if block is None:
        raise ValueError('XP4 lens mount needs a declared SPI controller')
    hz = next((row.get('frequency_hz') for row in soc.get('clocks', ()) if row['id'] == block.get('clock_id')), None)
    if type(hz) is not int or hz <= 0 or hz % 1_000_000:
        raise ValueError('XP4 lens SPI clock needs whole ticks per microsecond')
    if mount['lens_part_id'] not in (record.get('parts') or ()):
        raise ValueError('XP4 lens mount needs an installed part')
    fitted = mount['lens_part_id'] if lens_part_id is None else lens_part_id
    part, _ = catalog.record('part', fitted)
    lens = part['model'].get('interface') or {}
    if lens.get('kind') != 'x-mount-lens':
        raise ValueError('Part %s is not an X-mount lens' % fitted)
    connections = {row['id']: row.get('signals', ()) for row in record.get('connections') or ()}

    def signals(identity, kind):
        if identity not in connections:
            raise ValueError('XP4 lens mount refers to missing connection ' + identity)
        return [row for row in connections[identity] if row['kind'] == kind]

    def pad(identity):
        pads = signals(identity, 'gpio')
        if len(pads) != 1:
            raise ValueError('XP4 lens connection %s needs one GPIO pad' % identity)
        return dict(port=pads[0]['port'], pin=pads[0]['pin'], active_high=pads[0]['active_level'])

    ready, interrupts = pad(mount['ready_connection_id']), signals(mount['ready_connection_id'], 'interrupt')
    if len(interrupts) != 1:
        raise ValueError('XP4 lens ready needs one interrupt route')
    description = {key: value for key, value in lens.items() if key != 'kind'}
    description.update(schema=part['schema'], id=part['id'])
    ticks = lambda us: -(-us * hz // 1_000_000)
    plain = lambda identity: {key: value for key, value in pad(identity).items() if key != 'active_high'}
    # A lens part declares its own detect contacts. A mount may read more sense pads than that: those are the
    # body's check, the same for every lens, and read the level their connection names. X-T4 2.12 (0x011f1950)
    # powers a lens only while pads 11.0, 11.1, 11.2 and 15.0 read 1, 0, 1 and 1.
    levels = list(lens['electrical']['sense_unpowered'])
    levels += [pad(identity)['active_high'] for identity in mount['sense_connection_ids'][len(levels):]]
    return dict(base=block['base'], detect=pad(mount['detect_connection_id']),
                ready=dict(ready, line=interrupts[0]['line']),
                supplies=[pad(identity) for identity in mount['supply_connection_ids']],
                sense=[plain(identity) for identity in mount['sense_connection_ids']],
                sense_unpowered=levels,
                timing={name + '_ticks': ticks(lens['timing'][name + '_us'])
                        for name in ('startup', 'busy', 'operation')},
                ticks_per_second=hz, lens=description, mounted=mount['mounted'], miso_high=mount['miso_high'],
                supply_data_only=mount.get('supply_data_only', False))


def _body(catalog, record, soc, power_on_inputs, execution_soc, dram_address_space):
    selected = _board(record)
    if dram_address_space is None:
        limit_bytes = record.get('dram_bytes')
        basis = selected['dram_basis']
        if limit_bytes is None:
            raise ValueError('Unknown installed DRAM capacity requires the firmware\'s DRAM address space')
    else:
        limit_bytes = dram_address_space.get('limit_bytes')
        basis = dram_address_space.get('basis')
        if (type(limit_bytes) is not int or limit_bytes <= 0 or limit_bytes % 4096
                or not isinstance(basis, str) or not basis.strip()):
            raise ValueError('Firmware DRAM address space requires aligned bytes and a basis')
    space = dict(limit_bytes=limit_bytes, basis=basis)
    bus_limit_bytes = None if dram_address_space is None else dram_address_space.get('bus_limit_bytes')
    if bus_limit_bytes is not None:
        if type(bus_limit_bytes) is not int or bus_limit_bytes <= limit_bytes or bus_limit_bytes % 4096:
            raise ValueError('Firmware DRAM bus limit requires aligned bytes above the address-space limit')
        space['bus_limit_bytes'] = bus_limit_bytes
    result = dict(schema=1, id=record['id'], soc_id=record['soc_id'], dram_address_space=space)
    result.update(selected.get('graph') or {})
    if 'block_overrides' in selected:
        result['block_overrides'] = deepcopy(selected['block_overrides'])
    lens_link = _xp4_lens_link(catalog, record, soc)
    if lens_link is not None:
        result['xp4_lens_link'] = lens_link
    for old, new in [('service_controllers', 'controllers'), ('gpio_irqs', 'pin_interrupts'),
                     ('connections', 'connections'), ('encoders', 'encoders'),
                     ('preview_activity', 'preview_activity'), ('touch_input', 'touch'),
                     ('counter_input_profile', 'counter_feedback'), ('face_register_mode', 'face_register_mode'),
                     ('sd_card_contacts', 'card_contacts'), ('lens_basis', 'lens_notes'),
                     ('panel_basis', 'panel_notes'), ('gpio_irq_basis', 'interrupt_notes'),
                     ('control_bus_basis', 'control_bus_notes'), ('limits', 'limits')]:
        if new in selected:
            result[old] = selected[new]
    result.update(selected.get('imaging') or {})
    sensor_attachment = record.get('sensor')
    if sensor_attachment and 'radiometry' in result.get('capture_color', {}):
        sensor_part, _ = catalog.record('part', sensor_attachment['part_id'])
        radiometry = sensor_part['model'].get('radiometry') or {}
        result['capture_color']['radiometry']['preview_field'] = radiometry.get('preview_field')
    if 'construction' in selected:
        result['construction'] = selected['construction']
    for key, identities in (selected.get('attachments') or {}).items():
        if any(identity not in (record.get('parts') or ()) for identity in identities):
            raise ValueError('Hardware profile selects an uninstalled part')
        values = [_embedded(identity, _part(catalog, identity)) for identity in identities]
        result[key] = values[0] if key == 'serial_part' else values
    chips = {chip['id']: chip for chip in record.get('control_bus_chips') or ()}
    sensor = (record.get('sensor') or {}).get('control_bus')
    result['control_bus_chips'] = [dict(index=index, address=chip['address'], channel=chip['channel'],
                                      polarity_selector=chip['polarity_selector'])
                                   for index, name in enumerate(selected.get('control_bus_order', []))
                                   for chip in [sensor if name == 'sensor' else chips[name]]]
    if soc['architecture'] == 'aarch64':
        result['ram'] = [dict(base=row['base'], size=row['bytes']) for row in record.get('ram_regions') or ()]
        result['ram'].extend(dict(base=row['base'], size=row['size']['bytes'])
                             for row in soc['memory_regions'] if row['kind'] == 'sram')
    parts = {}
    for wire in record.get('wiring') or ():
        if wire['target_id'] in (record.get('parts') or ()):
            part, _ = catalog.record('part', wire['target_id'])
            interface = part.get('model', {}).get('interface', {})
            if part['model']['kind'] == 'peripheral':
                kind = interface['kind']
                parts[wire['source_id']] = dict(kind={'audio-serial-output': 'audio-spi-sink',
                    'imaging-serial-output': 'imaging-serial-sink'}.get(kind, kind))
        elif wire['signal'] == 'pulse' and wire['source_id'] in (record.get('parts') or ()):
            part, _ = catalog.record('part', wire['source_id'])
            if part['model'].get('interface', {}).get('kind') == 'focus-actuator':
                parts[wire['target_id']] = dict(kind='timer-focus-capture')
    if soc['architecture'] == 'aarch64':
        attachments = {row['attachment'] for row in execution_soc['blocks'] if 'attachment' in row}
        parts = {name: value for name, value in parts.items() if name in attachments}
    result['parts'] = parts
    result['controls'] = dict(kind=record['id'], key_samples=(record.get('hardware') or {}).get('keypad_samples', {}))
    # The run's service-entry inputs replace the body's resting ones; a cable
    # is a run choice, so the resting inputs connect none.
    reset = deepcopy(power_on_inputs if power_on_inputs is not None
                     else (record.get('hardware') or {}).get('reset_inputs'))
    if reset is not None:
        if 'inputs' in reset:
            reset['inputs'].setdefault('usb_connected', False)
        result.update(reset)
    _notes(result, catalog.notes('body', record['id']))
    return result


def _firmware(catalog, record, body, soc, profile_id, entry, rom):
    layouts = record.get('layouts') or {}
    if profile_id is None:
        result = {}
        annotation = {}
    else:
        try:
            result = deepcopy(layouts['profiles'][identifier(profile_id)])
        except KeyError as error:
            raise ValueError('Unknown firmware execution profile: ' + profile_id) from error
        annotation = catalog.notes('firmware', record['id'], profile_id)
    install = record.get('installation') or {}
    if soc.get('runtime_abi') == 'armv8a-shared-v1':
        result['initial_image_regions'] = deepcopy(install.get('image_sections', []))
    result.update(schema=1, firmware_id=record['id'], source_sha256=record['update']['sha256'],
                  board_id=body['id'], soc_id=soc['id'])
    for old, new in [('entry_labels', 'entry_labels'), ('flash_dat_bias', 'flash_offset'),
                     ('loader_validation', 'loader_validation')]:
        if new in install:
            result[old] = install[new]
    diagnostics = [
        dict(name=row['name'], offset=row['native_flash_offset'], address=row['address'])
        for row in install.get('image_sections') or ()
        if row.get('native_flash_offset') is not None and row['name'] in ('kernel0', 'kernel1')]
    if diagnostics:
        result['diagnostic_headers'] = diagnostics
    if soc.get('id') == 'exr2':
        from .exr2_entry_facts import derive
        result.update(derive(entry, rom))
    if record.get('boot_rom'):
        result['rom'] = {**record['boot_rom']['content'], 'basis': result.pop('rom_basis', '')}
    if 'reset_release' not in result and record.get('reset_release'):
        result['reset_release'] = deepcopy(record['reset_release'])
    for old, new, kind in [('control_bus_views', 'control_bus_tables_id', 'control_bus_tables'),
                           ('storage_fixture', 'storage_layout_id', 'storage_layout')]:
        if new in result:
            identity = result.pop(new)
            view = layouts['views'][identity]
            if view['kind'] != kind:
                raise ValueError('Firmware view kind differs from its selected purpose')
            result[old] = _embedded(identity, _firmware_view(catalog, record, identity, kind))
    if 'usb_interrupt_tables' in result:
        result['usb_irq_wiring'] = dict(views=result.pop('usb_interrupt_tables'))
    for key in ('device_blobs',):
        if key in annotation:
            result[key] = annotation[key]
    if 'input_manifest' in annotation:
        result['manifest'] = annotation['input_manifest']
    if 'persistent_inputs' in annotation:
        result['persistent_inputs'] = deepcopy(annotation['persistent_inputs'])
        result['persistent_inputs']['geometry'] = annotation['persistent_geometry']
    for name, location in annotation.get('input_assets', {}).items():
        result['persistent_inputs']['assets'][name].update(location)
    _notes(result, annotation)
    return result


BODY_ADDED_MAPS = frozenset({'h264_encoder', 'osd_window_enable_offset', 'dmp_pixmap_readback'})


def resolve_parts(entry, *, firmware_profile_id=None, power_on_inputs=None, root=ROOT):
    """Resolve the firmware's body and processor and reject a missing firmware profile.

    No CPU is constructed and no firmware bytes are consumed here. Existing
    factory verification still checks image windows and wiring.
    """
    catalog = _Catalog(root)
    firmware, firmware_path = catalog.record('firmware', entry['id'])
    if firmware['update'] != {key: entry['source'][key] for key in ('size', 'sha256')}:
        raise ValueError('Reference firmware differs from the registry update identity')
    body, body_path = catalog.record('body', firmware['body_id'])
    soc, soc_path = catalog.record('soc', body['soc_id'])
    projected_soc = _soc(catalog, soc, catalog.notes('soc', soc['id']))
    rom = {}
    if soc.get('id') == 'exr2' and firmware.get('boot_rom'):
        from .exr2_entry_facts import record as boot_rom_record
        rom = boot_rom_record(firmware, root=catalog.root)
    parts = dict(soc=projected_soc,
                 board=_body(catalog, body, soc, power_on_inputs,
                             projected_soc, firmware.get('dram_address_space')),
                 firmware=_firmware(catalog, firmware, body, projected_soc, firmware_profile_id, entry, rom))
    overrides = parts['board'].pop('register_maps', {})
    if overrides:
        # Match the body additions accepted by the X-Processor Pro assembly
        # (FujiMod emulator-boot `register_maps`).
        if set(overrides) - set(parts['soc']['register_maps']) - BODY_ADDED_MAPS:
            raise ValueError('Body register behavior names an undeclared processor map')
        if any(value is None for value in overrides.values()):
            raise ValueError('Body register behavior cannot remove a processor map')
        maps = parts['soc']['register_maps']
        # Body register blocks join the processor's blocks, as in the board
        # assembly; a processor block at the same base wins.
        blocks = overrides.pop('register_blocks', [])
        bases = {block['base'] for block in maps.get('register_blocks', [])}
        added = [block for block in blocks if block['base'] not in bases]
        if added:
            maps['register_blocks'] = [*maps.get('register_blocks', []), *added]
        maps.update(overrides)
    raw = {role: encoded(value) for role, value in parts.items()}
    refs = dict(soc=soc_path, board=body_path, firmware=firmware_path)
    for relative in catalog.sources:
        refs.setdefault(relative, relative)
    return ReferenceParts(parts, raw, refs, rom)


def _firmware_view(catalog, record, identity, kind):
    identity = identifier(identity)
    view = (record.get('layouts') or {}).get('views', {}).get(identity)
    if view is None or view['kind'] != kind:
        raise ValueError('No ' + kind + ' view ' + identity + ' for ' + record['id'])
    data = dict(schema=1, firmware_id=record['id'], source_sha256=record['update']['sha256'], **deepcopy(view['data']))
    extra = catalog.notes('firmware_view', record['id'], identity)
    if extra.get('storage_signature'):
        signature = extra['storage_signature']
        data['cfgdata']['synthetic_signature'] = dict(offset=signature['offset'], hex=bytes(signature['bytes']).hex())
    for row in data.get('raw_records', []):
        if row['name'] in extra.get('nondefault_records', {}):
            row['nondefault_bytes'] = [dict(offset=seed['offset'], hex=bytes(seed['bytes']).hex())
                                      for seed in extra['nondefault_records'][row['name']]]
    _notes(data, extra)
    return data


def resolve_part(part_id, *, root=ROOT):
    """Project one checked reusable part for isolated device construction."""
    return _part(_Catalog(root), identifier(part_id))


def resolve_view(entry, view_id, *, kind, root=ROOT):
    """Select one typed firmware table by identity and required view kind."""
    catalog = _Catalog(root)
    record, _ = catalog.record('firmware', entry['id'])
    if record['update']['sha256'] != entry['source']['sha256']:
        raise ValueError('Firmware view differs from registry update identity')
    return _embedded(view_id, _firmware_view(catalog, record, view_id, kind))


def resolve_firmware(firmware_id, *, root=ROOT):
    """One firmware catalog record, for an explicit isolated harness."""
    record, _ = _Catalog(root).record('firmware', firmware_id)
    return deepcopy(record)


def resolve_soc(soc_id, *, root=ROOT):
    """Resolve a processor-only contract for an explicit isolated harness."""
    catalog = _Catalog(root)
    record, _ = catalog.record('soc', soc_id)
    return _soc(catalog, record, catalog.notes('soc', soc_id))


def xp4_lens_link_for_firmware(firmware_id, *, lens_part_id=None, root=ROOT):
    """The catalog-derived XP4 lens link of one firmware's body, whether or not `resolve_parts` attaches it.

    `XP4_LENS_BODIES` stays the default opt-in for every board this launcher builds; a caller that needs
    the link for an isolated run (the X-E4 stock lens guide) derives it here for that body alone, so no
    other run's board gains the mount the capture path regresses on. `lens_part_id` fits another catalog lens
    in place of the body's own. None for a body with no lens mount."""
    catalog = _Catalog(root)
    firmware, _ = catalog.record('firmware', firmware_id)
    body, _ = catalog.record('body', firmware['body_id'])
    soc, _ = catalog.record('soc', body['soc_id'])
    projected = _soc(catalog, soc, catalog.notes('soc', soc['id']))
    return _xp4_lens_link(catalog, body, projected, lens_bodies=frozenset({body['id']}), lens_part_id=lens_part_id)


def interrupt_output(soc, source_block, output_id):
    """Return exactly one processor route for a named physical output."""
    return catalog_blocks.interrupt_output(soc, source_block, output_id)
