"""Generate FujiMod `control-ids.generated.json` from the private control locators.

For every catalog firmware whose body has a hand-maintained `controls.json`,
the scanner, encoder and interface locators run over the firmware image. Each
located input is written with its event, debug key, scanner witness and
electrical predicate, and is claimed by the control whose binding names it, by
a body connection detector (card, cable, door), or left unclaimed. A binding
that names an input the firmware lacks is an error.

    python -m tools.bringup.control_ids --write
    python -m tools.bringup.control_ids --check
"""
import argparse
import json
import sys
from dataclasses import dataclass, field
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SCHEMA = 'https://fujimod.com/schemas/control-ids.schema.json'
GENERATED = 'control-ids.generated.json'
# The EXR Processor II and Milbeaut EV9XES scanners store UI events in their rows;
# other processors store physical keys and translate them through a located table.
DIRECT_EVENT_PROCESSORS = ('EXR Processor II', 'unassessed')


class ControlIdsError(ValueError):
    pass


@dataclass
class Located:
    """Locator output for one firmware, in locator vocabulary."""
    firmware_id: str
    processor: str
    arch: str
    debug_keys: list
    native: dict | None
    rows: list
    by_event: dict
    readers: dict
    scanner: dict
    interfaces: dict = field(default_factory=dict)
    translation: dict | None = None

    @property
    def native_rows(self):
        return None if self.native is None else self.native['rows']

    def event(self, row):
        """UI event delivered for a scanner row, or None when the translation
        table has no row for its physical key and the firmware delivers none."""
        if self.translation is None:
            return row['physical']
        return self.translation['rows'].get(row['physical'])

    @property
    def events(self):
        return set(self.by_event) | {self.event(row) for row in self.rows} - {None}


def _debug_vocabulary(corpus, checked):
    """The checked debug key table, plus the `K_Q` name facts.json publishes.

    Bodies whose table lacks `K_Q` get it from the Q menu locator's proof
    (quick_root.debug_keys), which runs the menu tree; this catalog reads that
    published result instead of importing the tree.
    """
    if any(row['name'] == 'K_Q' for row in checked):
        return checked
    path = corpus.entry['_dir'] / 'facts.json'
    published = json.loads(path.read_text())['facts'].get('debug_keys', {}).get('value') if path.is_file() else None
    named = [row for row in published or () if row['name'] == 'K_Q']
    return [*checked, *named]


def locate(firmware_id, index=None):
    """Run the static scanner, name, encoder and interface locators."""
    from .locators.corpus import Corpus
    from .locators import control_inputs, remote_menu
    from .locators.control_names import key_names
    from .locators.control_interfaces import arm_power, arm_touch

    corpus = Corpus(firmware_id, families=index)
    debug = _debug_vocabulary(corpus, remote_menu.debug_keys(corpus)['value'])
    native = []
    for entry in control_inputs.members(corpus, 'ui_key_debug_name', [('x70-110', 0x8bf638)]):
        try:
            native.append(key_names(corpus, entry))
        except ValueError:
            continue
    native = native[0] if len(native) == 1 else None
    vocabulary = {row['event']: row for row in debug}
    for row in (native or {}).get('rows', []):
        vocabulary.setdefault(row['event'], dict(name=row['name'], event=row['event']))
    located = control_inputs.locate(corpus, list(vocabulary.values()))
    scan = control_inputs.scanner(corpus)
    translation = (None if corpus.entry['generation'].get('processor') in DIRECT_EVENT_PROCESSORS
                   else control_inputs.translation_table(corpus, scan, list(vocabulary.values())))
    interfaces = {}
    if corpus.arch == 'arm32':
        for locator in (arm_power, arm_touch):
            try:
                value = locator(corpus)
            except (ValueError, KeyError):
                continue
            interfaces[value['kind']] = value
    return Located(
        firmware_id=firmware_id,
        processor=corpus.entry['generation'].get('processor'),
        arch=corpus.arch,
        debug_keys=[dict(name=row['name'], event=row['event']) for row in debug],
        native=native,
        rows=scan['rows'],
        by_event=located.by_event,
        readers=located.readers,
        scanner=located.scanner,
        interfaces=interfaces,
        translation=translation,
    )


# Body wiring.

def _signal_matches(signal, wanted):
    if signal['kind'] != wanted['kind']:
        return False
    if wanted['kind'] == 'gpio':
        return (signal['port'], signal['pin']) == (wanted['port'], wanted['pin'])
    if wanted['kind'] == 'adc':
        return signal['channel'] == wanted['channel']
    return False


def scheme_id(value):
    """Body connection identity for a located electrical input."""
    if value['kind'] == 'adc':
        return f"controls-adc-{value['channel']}"
    if value['kind'] == 'gpio':
        return f"controls-gpio-{value['port']}-{value['pin']}"
    if value['kind'] == 'gpio_contacts':
        return 'controls-contacts-' + '-'.join(f"{p['port']}-{p['pin']}" for p in value['pins'])
    if value['kind'] == 'adc_transition':
        return 'controls-encoder-adc-' + '-'.join(str(channel) for channel in value['channels'])
    if value['kind'] in ('gpio_quadrature','gpio_transition'):
        return 'controls-encoder-' + '-'.join(f"{p['port']}-{p['pin']}" for p in value['pins'])
    raise ControlIdsError('No body connection scheme for ' + value['kind'])


def find_connection(connections, value):
    """The existing body connection carrying this located input, if any."""
    if value['kind']=='adc_transition':
        matches=[c['id'] for c in connections if c['signals']
            and all(signal['kind']=='adc' for signal in c['signals'])
            and [signal['channel'] for signal in c['signals']]==value['channels']]
        return matches[0] if len(matches)==1 else None
    if value['kind'] in ('gpio_quadrature','gpio_contacts','gpio_transition'):
        pins = {(p['port'], p['pin']) for p in value['pins']}
        matches = [c for c in connections if c['signals'] and all(s['kind'] == 'gpio' for s in c.get('signals', ()))
                   and {(s['port'], s['pin']) for s in c['signals']} == pins
                   and (value['kind'] not in ('gpio_contacts','gpio_transition') or
                        [(s['port'],s['pin']) for s in c['signals']] ==
                        [(p['port'],p['pin']) for p in value['pins']])]
        return matches[0]['id'] if len(matches) == 1 else None
    if value['kind'] == 'serial_status':
        matches = [c['id'] for c in connections if any(
            s['kind'] == 'serial_status' and (s['register'], s['mask']) == (value['register'], value['mask'])
            for s in c.get('signals', ()))]
        return matches[0] if len(matches) == 1 else None
    if value['kind'] not in ('adc', 'gpio'):
        return None
    matches = [c for c in connections if any(_signal_matches(s, value) for s in c.get('signals', ()))]
    single = [c for c in matches if len(c['signals']) == 1]
    if len(single) == 1:
        return single[0]['id']
    if len(matches) == 1:
        return matches[0]['id']
    return None


def electrical_values(located, row):
    """Locator values for one scanner row, excluding other rows of the event."""
    return [value for value in located.by_event.get(located.event(row), [])
            if value.get('scanner_record', {}).get('address') == row['address']]


def encoder_values(located):
    rows = {located.event(row) for row in located.rows} - {None}
    return {event: [v for v in values if v['kind'] in ('gpio_quadrature', 'adc_quadrature','gpio_transition','adc_transition')]
            for event, values in sorted(located.by_event.items()) if event not in rows}


def wiring(connections, located_firmwares):
    """New control connections for every located electrical input lacking one."""
    added = {}
    levels = {}
    for located in located_firmwares:
        values = []
        for row in located.rows:
            values += [(v, row) for v in electrical_values(located, row)]
        for encoder in encoder_values(located).values():
            values += [(v, None) for v in encoder]
        expanded=[]
        for value,row in values:
            if value['kind']=='adc_conjunction':
                expanded.extend((dict(kind='adc',**term),row) for term in value['terms'])
            else:expanded.append((value,row))
        values=expanded
        for value, row in values:
            if value['kind'] not in ('adc', 'gpio', 'gpio_quadrature', 'gpio_contacts','gpio_transition','adc_transition'):
                continue
            if value['kind'] == 'gpio' and 'active_level' not in value:
                continue
            if find_connection(connections + list(added.values()), value) is not None:
                continue
            identifier = scheme_id(value)
            if value['kind'] == 'adc':
                signals = [dict(kind='adc', channel=value['channel'], threshold=None)]
            elif value['kind']=='adc_transition':
                signals=[dict(kind='adc',channel=channel,threshold=None) for channel in value['channels']]
            elif value['kind'] == 'gpio':
                levels.setdefault(identifier, set()).add(bool(value['active_level']))
                signals = [dict(kind='gpio', port=value['port'], pin=value['pin'], active_level=True)]
            else:
                signals = [dict(kind='gpio', port=p['port'], pin=p['pin'], active_level=True)
                           for p in value['pins']]
            added[identifier] = dict(id=identifier, kind='control', signals=signals)
    for identifier, seen in levels.items():
        # A contact read at both levels (a two-position lever) rests low.
        added[identifier]['signals'][0]['active_level'] = seen == {True}
    return added


# Hand bindings.

def bindings(controls):
    """(control id or pad member, binding) for every declared input binding.

    The catalog omits an unbound binding and an empty stage, direction or
    position list, so an absent field reads as unbound.
    """
    out = []
    for cid, control in controls['controls'].items():
        behavior = control.get('behavior')
        if behavior is None:
            continue
        kind = behavior['kind']
        if kind == 'button':
            out.append((cid, behavior.get('press')))
        elif kind == 'shutter':
            out += [(cid, b) for stage in behavior.get('stages', {}).values() if stage is not None for b in stage]
        elif kind == 'pad':
            out += [(f'{cid}.{d}', b) for d, b in behavior.get('directions', {}).items()]
            out.append((cid, behavior.get('press')))
        elif kind == 'rocker':
            out += [(cid, behavior.get(action)) for action in ('decrease', 'increase', 'press')]
        elif kind in ('dial', 'ring'):
            motion = behavior['motion']
            if motion['kind'] == 'steps':
                out += [(cid, motion.get('decrease')), (cid, motion.get('increase'))]
            else:
                out += [(cid, p.get('key')) for p in motion.get('positions', [])]
            out.append((cid, behavior.get('press')))
        elif kind in ('switch', 'lever'):
            out += [(cid, p.get('key')) for p in behavior.get('positions', [])]
    return [(cid, binding) for cid, binding in out if binding is not None]


def claims(controls, located):
    """Event -> (owning control identity, bound debug key or None); refuses missing inputs."""
    debug = {row['name']: row['event'] for row in located.debug_keys}
    native = {row['name']: row['event'] for row in (located.native_rows or [])}
    events = located.events
    owners = {}
    for target, binding in bindings(controls):
        if binding['kind'] == 'lens_aperture_ring':
            # The mounted lens reads its ring and reports it over the lens link; no body
            # scanner row carries it, so it claims no event.
            continue
        if binding['kind'] == 'debug_key':
            name = binding['name']
            if name not in debug:
                raise ControlIdsError(f'{located.firmware_id}: {target} names debug key {name}, which the firmware lacks')
            event = debug[name]
        elif binding['kind'] == 'native_input':
            name = binding['name']
            if name not in native:
                raise ControlIdsError(f'{located.firmware_id}: {target} names native input {name}, which the firmware lacks')
            event = native[name]
            if event not in events:
                raise ControlIdsError(f'{located.firmware_id}: {target} names native input {name}, which the firmware does not scan')
        elif binding['kind'] == 'scanner_row':
            row_id = binding['row']
            if not isinstance(row_id, str) or not row_id.startswith('row-'):
                raise ControlIdsError(f'{located.firmware_id}: {target} has an invalid scanner row identity {row_id!r}')
            try:
                row_index = int(row_id.removeprefix('row-'))
            except ValueError as error:
                raise ControlIdsError(f'{located.firmware_id}: {target} has an invalid scanner row identity {row_id!r}') from error
            if row_index < 0 or row_index >= len(located.rows) or row_id != f'row-{row_index}':
                raise ControlIdsError(f'{located.firmware_id}: {target} names missing scanner row {row_id}')
            event = located.event(located.rows[row_index])
            if event is None or event not in events:
                raise ControlIdsError(f'{located.firmware_id}: {target} names a scanner row with no UI event: {row_id}')
        else:
            raise ControlIdsError(f'{located.firmware_id}: {target} uses unsupported input binding {binding["kind"]}')
        previous = owners.get(event)
        key = binding['name'] if binding['kind'] == 'debug_key' else None
        if previous is not None and (previous[0] != target or previous[1] != key):
            raise ControlIdsError(f'{located.firmware_id}: event {event} is claimed by {previous[0]} and {target}')
        owners[event] = (target, key)
    return owners


# Document.

def _electrical(value, row, connection_id):
    if value.get('conditions_unresolved'):
        return None
    if value['kind']=='adc_conjunction':
        terms=value['terms']
        if (not isinstance(connection_id,list) or len(connection_id)!=len(terms)
                or not 2<=len(terms)<=12 or any(not isinstance(c,str) or not c for c in connection_id)
                or len(set(connection_id))!=len(connection_id)
                or value.get('expected_result') not in (0,1)):
            return None
        if any(set(t['interval'])!={'kind','lower','upper'}
               or t['interval']['kind'] not in ('literal','configuration_u16') for t in terms):
            return None
        return dict(kind='adc_conjunction',terms=[dict(connection_id=c,interval=dict(t['interval']))
                    for c,t in zip(connection_id,terms)],callback=value['via_callback'],
                    expected_result=value['expected_result'])
    if value['kind'] == 'gpio_contacts' and row is not None and row['kind'] == 5 and row['upper'] == 1:
        return dict(kind='gpio_contacts',connection_id=connection_id,
                    expected_levels=[bool(level) for level in value['levels']],callback=value['via_callback'])
    if value['kind'] == 'gpio_transition':
        return dict(kind='gpio_transition',connection_id=connection_id,
                    phase_map=value['phase_map'],transitions=value['transitions'],
                    decoder_event=value['event'],guard=value['guard'],threshold=value['threshold'])
    if value['kind']=='adc_transition':
        return dict(kind='adc_transition',connection_id=connection_id,
            phase_map=value['phase_map'],transitions=value['transitions'],
            decoder_event=value['event'],calibration_offsets=value['calibration_offsets'])
    if value['kind'] == 'adc':
        if 'interval' in value:
            intervals = [value['interval']]
            callback = expected = None
        elif 'via_callback' in value:
            intervals = value['intervals']
            callback, expected = value['via_callback'], value['expected_result']
        else:
            return None
        def bounds(interval):
            return dict(kind=interval['kind'], lower=interval['lower'], upper=interval['upper'])

        def checked(interval):
            # Conditions come only from a proved callback; exclusions are plain bounds.
            result = bounds(interval)
            if 'when' in interval:
                result['when'] = dict(interval['when'])
            if interval.get('unless'):
                result['unless'] = [bounds(excluded) for excluded in interval['unless']]
            return result

        if any(i['kind'] not in ('literal', 'configuration_u16') for i in intervals):
            return None
        if any(e['kind'] not in ('literal', 'configuration_u16') for i in intervals for e in i.get('unless', ())):
            return None
        if callback is None and any('when' in i or i.get('unless') for i in intervals):
            return None
        return dict(kind='adc', connection_id=connection_id,
                    intervals=[checked(i) for i in intervals],
                    callback=callback, expected_result=expected)
    if value['kind'] == 'gpio' and 'active_level' in value and row is not None:
        if row['kind'] == 2:
            scanner = dict(kind='direct')
        elif row['kind'] == 4:
            scanner = dict(kind='combined', source=row['source'], lower=row['lower'], upper=row['upper'])
        else:
            return None
        return dict(kind='gpio', connection_id=connection_id,
                    expected_level=bool(value['active_level']), scanner=scanner)
    if value['kind'] == 'serial_status' and row is not None:
        # The callback reports pressed while the latch bits are clear.
        return dict(kind='serial_status', connection_id=connection_id, endpoint=value['endpoint'],
                    register=value['register'], mask=value['mask'],
                    active_value=0 if value['expected_result'] == 1 else value['mask'])
    if value['kind'] == 'gpio_quadrature' and 'cycle_sign' in value:
        if value['cycle_sign'] not in (-1, 1):
            return None
        return dict(kind='gpio_fixed_cycle', connection_id=connection_id,
                    cycle_sign=value['cycle_sign'])
    if value['kind'] == 'gpio_quadrature' and 'phase_map' in value:
        return dict(kind='gpio_quadrature', connection_id=connection_id,
                    phase_map=value['phase_map'], transitions=value['transitions'],
                    reset=value['reset'], decoder_event=value['event'],
                    guard=value['guard'], threshold=value['threshold'])
    return None


def _interface(kind, value, connections):
    if kind == 'power_switch':
        gpio = value['gpio']
        connection = find_connection(connections, dict(kind='gpio', port=gpio['port'], pin=gpio['pin']))
        if connection is None:
            return None, None
        return connection, dict(kind='power_switch', connection_id=connection,
                                saved_inputs=gpio['saved_inputs'], **value['serial'])
    if kind == 'prefixed_touch':
        matches = [c['id'] for c in connections if len(c['signals']) == 1
                   and c['signals'][0]['kind'] == 'serial'
                   and (c['signals'][0]['address'], c['signals'][0]['channel']) == (value['address'], value['channel'])]
        if len(matches) != 1:
            return None, None
        fields = ('mode', 'register', 'report_bytes', 'contacts', 'coordinate_bits', 'width',
                  'height', 'offset_tags', 'irq', 'priority', 'irq_mode', 'decoded')
        return matches[0], dict(kind='prefixed_touch', connection_id=matches[0],
                                **{key: value[key] for key in fields})
    return None, None


def document(firmware, body, controls, located):
    """FirmwareControlIds for one firmware; refuses missing bound inputs first."""
    owners = claims(controls, located)
    connections = [c for c in body.get('connections', ()) if c.get('signals')]  # signalless links carry no inputs
    kinds = {c['id']: c['kind'] for c in connections}
    debug_at = {}
    for row in located.debug_keys:
        debug_at.setdefault(row['event'], []).append(row['name'])

    row_counts = {}
    for row in located.rows:
        event = located.event(row)
        if event is not None:
            row_counts[event] = row_counts.get(event, 0) + 1

    def target_of(event, connection_id):
        if event in owners:
            target = owners[event][0]
            # Some events have several wired sources. The X100F has both shutter
            # contacts and separate ADC callbacks for S1/S2. Only the contacts
            # belong to the shutter button. Pad members share the parent's wires.
            declared = controls['controls'][target.split('.')[0]].get('connection_ids')
            if row_counts.get(event, 0) < 2 or (
                    connection_id is not None and (not declared or connection_id in declared)):
                return dict(kind='control', control_id=target)
        if connection_id is not None and kinds[connection_id] != 'control':
            return dict(kind='connection', connection_id=connection_id)
        return dict(kind='unclaimed')

    def debug_key(event):
        if event in owners:
            target, key = owners[event]
            if key is not None:
                return key
            return None
        names = debug_at.get(event, [])
        return names[0] if len(names) == 1 else None

    def witness(index, row):
        return dict(index=index, witness=dict(
            physical_key=row['physical'], input_kind=f"kind_{row['kind']}", source=row['source'],
            lower=row['lower'], upper=row['upper']))

    inputs = []
    undelivered = []
    for index, row in enumerate(located.rows):
        event = located.event(row)
        if event is None:
            undelivered.append(witness(index, row))
            continue
        values = electrical_values(located, row)
        electrical = connection_id = None
        if len(values) == 1:
            if values[0]['kind']=='adc_conjunction':
                ids=[find_connection(connections,dict(kind='adc',**t)) for t in values[0]['terms']]
                electrical=_electrical(values[0],row,ids)
                if electrical is not None:connection_id=ids[0]
            else:connection_id = find_connection(connections, values[0])
            if connection_id is not None and electrical is None:
                electrical = _electrical(values[0], row, connection_id)
        inputs.append(dict(
            id=f'row-{index}', event=event, debug_key=debug_key(event),
            target=target_of(event, connection_id),
            scanner=witness(index, row), electrical=electrical))
    for event, values in encoder_values(located).items():
        electrical = connection_id = None
        if len(values) == 1 and values[0]['kind'] in ('gpio_quadrature','gpio_transition','adc_transition'):
            connection_id = find_connection(connections, values[0])
            if connection_id is not None:
                electrical = _electrical(values[0], None, connection_id)
        inputs.append(dict(
            id=f'encoder-{event}', event=event, debug_key=debug_key(event),
            target=target_of(event, connection_id), scanner=None, electrical=electrical))
    # Bound debug keys outside the scanner and encoders (lens rings, ladder
    # dials), or scanned at several unwired rows, are still sent by the debug
    # transport.
    claimed_connections = {
        item['electrical']['connection_id']
        for item in inputs
        if item['electrical'] is not None and 'connection_id' in item['electrical']
    }
    for connection in connections:
        cid = connection['id']
        if cid.startswith('controls-contacts-') and cid not in claimed_connections:
            raise ControlIdsError(f"{firmware['id']}: declared contact connection {cid} went unclaimed")
    claimed = {item['event'] for item in inputs if item['target']['kind'] == 'control'}
    for event, (target, key) in sorted(owners.items()):
        if event not in claimed:
            inputs.append(dict(
                id=f'debug-{event}', event=event, debug_key=key,
                target=dict(kind='control', control_id=target), scanner=None, electrical=None))
    interfaces = {}
    for kind, value in sorted(located.interfaces.items()):
        connection_id, interface = _interface(kind, value, connections)
        if interface is not None:
            interfaces[connection_id] = interface
    scanner = located.readers.get('scanner')
    calibration = located.readers.get('calibration')
    native = located.native
    return dict({
        '$schema': SCHEMA, 'schema': 1,
        'id': firmware['id'] + '-control-ids', 'firmware_id': firmware['id'],
        'scanner': located.scanner,
        'input_readers': dict(
            calibration=None if calibration is None else calibration['reader'],
            # The located reader is `ldrb [record + offset]; cmp #1; moveq #1`.
            scanner=None if scanner is None else dict(
                stable_offset=scanner['stable_offset'], stable_width=1,
                pressed_value=1, released_value=0,
                routine=dict(address=scanner['reader'], size=scanner['size'],
                             sha256=scanner['sha256']))),
        'native_key_names': None if native is None else dict(
            rows=[dict(event=r['event'], name=r['name'], string_address=r['string_address'])
                  for r in native['rows']],
            reader=native['reader'], size=native['size'], sha256=native['sha256']),
        'event_translation': None if located.translation is None else dict(
            address=located.translation['address'], stride=located.translation['stride'],
            sha256=located.translation['sha256'],
            rows=[dict(physical_key=key, event=event)
                  for key, event in located.translation['rows'].items()]),
        'debug_keys': located.debug_keys,
        'inputs': inputs,
        'undelivered_rows': undelivered,
        'interfaces': interfaces,
    })


def catalog_firmwares():
    """(firmware document, body document, controls document, directory) with hand controls."""
    from tools import catalog_records, firmware_registry as registry
    by_sha = {}
    for identifier, entry in registry.entries().items():
        if entry['_dir'].is_relative_to(registry.FIRMWARE):
            by_sha.setdefault(entry['source']['sha256'], []).append(identifier)
    for directory, firmware in catalog_records.firmware_records().values():
        controls = catalog_records.body_controls(firmware['body_id'])
        if controls is None:
            continue
        update = firmware.get('update')
        registered = by_sha.get(update['sha256'], []) if update else []
        if firmware['id'] not in registered:
            raise ControlIdsError(f"{firmware['id']} has no registered firmware with its update image")
        yield firmware, catalog_records.body(firmware['body_id']), controls, directory


def render(value):
    return json.dumps(value, indent=2, ensure_ascii=False) + '\n'


def generate(selected=None, *, report=False, check_report=False):
    """Generate each firmware independently and retain every publication failure."""
    from tools import catalog_records, firmware_registry as registry
    from .generation_report import record, failure, verify
    published = catalog_records.firmware_records()
    outputs = {}
    stale_reports = []
    for fid, entry in sorted(registry.entries().items()):
        if not entry['_dir'].is_relative_to(registry.FIRMWARE) or selected and fid not in selected:
            continue
        errors = []
        try:
            if fid not in published:
                raise ControlIdsError('No catalog firmware, body, and physical-control records are published')
            directory, firmware = published[fid]
            if not firmware.get('update') or firmware['update']['sha256'] != entry['source']['sha256']:
                raise ControlIdsError('Catalog update identity differs from the supplied firmware')
            body = catalog_records.body(firmware['body_id'])
            controls = catalog_records.body_controls(firmware['body_id'])
            if controls is None:
                raise ControlIdsError(f"{firmware['body_id']} has no physical-control record")
            located = locate(fid)
            outputs[directory / GENERATED] = render(document(firmware, body, controls, located))
        except Exception as error:
            errors = [failure('controls', error)]
            print(f"{fid}: controls: {errors[0]['reason']}", file=sys.stderr, flush=True)
        if report:
            record(entry, 'controls', errors)
        if check_report and not verify(entry, 'controls', errors):
            stale_reports.append(fid)
    if stale_reports:
        raise ControlIdsError('Generation report is stale for: ' + ', '.join(stale_reports))
    return outputs


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument('--write', action='store_true')
    mode.add_argument('--check', action='store_true')
    parser.add_argument('firmware', nargs='*', help='limit to these catalog firmware ids')
    args = parser.parse_args(argv)
    try:
        outputs = generate(set(args.firmware), report=args.write, check_report=args.check)
    except ControlIdsError as error:
        print(f'error: {error}', file=sys.stderr)
        return 1
    stale = []
    for path, text in sorted(outputs.items()):
        firmware_id = json.loads(path.with_name('firmware.json').read_text())['id']
        current = path.read_text() if path.is_file() else None
        status = 'written'
        if current != text:
            if args.write:
                path.write_text(text)
            else:
                stale.append(path)
                status = 'differs'
        print(f'{firmware_id}: {status}')
    if stale:
        for path in stale:
            print(f'stale: {path.relative_to(ROOT)}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
