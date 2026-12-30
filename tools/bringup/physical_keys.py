"""Native body-key transport over checked control facts and guest virtual time."""
import math

from emulator.testbed.body_keys import BodyKeys


_NAND_CONFIGURATION = {}


def declared_nand_configuration(firmware_id):
    """The body's factory configuration image and declaration, or (None, None).

    The stock firmware loads its configuration, including the ADC window words,
    from this stored NAND image. Reading the same declared update-image bytes
    makes the host ADC level and the emulated firmware's thresholds one input.
    The page is the update payload after inversion, as NAND stores it.
    """
    import hashlib
    from tools import firmware_registry as registry
    from .reference_inputs import calibration_input
    entry = registry.load(firmware_id)
    key = (firmware_id, entry['source']['sha256'])
    if key in _NAND_CONFIGURATION:
        return _NAND_CONFIGURATION[key]
    profile = calibration_input(entry)
    declaration = (profile.get('nand_configuration') or {}).get(firmware_id)
    if declaration is None:
        _NAND_CONFIGURATION[key] = (None, None)
        return _NAND_CONFIGURATION[key]
    try:
        offset = int(str(declaration['offset']), 0)
        size = int(str(declaration['size']), 0)
    except (KeyError, TypeError, ValueError):
        raise ValueError('NAND configuration declaration requires numeric offset and size')
    if offset < 0 or size <= 0:
        raise ValueError('NAND configuration declaration requires a positive extent')
    from fujimod import firmware as native_firmware
    source = registry.source_path(entry).read_bytes()
    payload = native_firmware.outer_header(source)['payload_offset']
    image = bytes(255 - value for value in source[payload+offset:payload+offset+size])
    if len(image) != size or hashlib.sha256(image).hexdigest() != declaration['sha256']:
        raise ValueError('NAND configuration image differs from its declared hash')
    _NAND_CONFIGURATION[key] = (image, declaration)
    return _NAND_CONFIGURATION[key]


def adc_input(document, read, key):
    """Resolve the selected body's ADC band and retain calibration read witnesses."""
    facts = document['facts']
    controls = facts['controls']['value']['controls']
    sources = [wire for c in controls.values() for wire in (c.get('input') or {}).get(key, [])]
    import json
    unique = {json.dumps(wire, sort_keys=True): wire for wire in sources}
    if len(unique) != 1:
        raise ValueError('Physical key requires one resolved input: ' + key)
    wire = next(iter(unique.values()))
    if wire.get('conditions_unresolved') or 'intervals' in wire:
        raise ValueError('Physical key requires resolved body contact composition: ' + key)
    if wire['kind']=='adc_conjunction':
        terms=wire.get('terms',[])
        if not 2<=len(terms)<=12 or wire.get('expected_result') not in (0,1):
            raise ValueError('Physical key requires distinct checked ADC terms: '+key)
        resolved_terms=[]
        channels=set();pins=set()
        for term in terms:
            if term.get('conditions_unresolved'):
                raise ValueError('Physical key requires one resolved ADC band: '+key)
            if term.get('kind')=='gpio' or 'port' in term:
                port,pin,level=(term.get(k) for k in ('port','pin','active_level'))
                if (any(type(v) is not int or not 0<=v<16 for v in (port,pin))
                        or type(level) is not int or level not in (0,1)
                        or (port,pin) in pins):
                    raise ValueError('Physical key requires distinct checked GPIO terms: '+key)
                pins.add((port,pin))
                resolved_terms.append(dict(kind='gpio',port=port,pin=pin,active_level=level))
            else:
                channel=term.get('channel')
                if type(channel) is not int or not 0<=channel<12 or channel in channels:
                    raise ValueError('Physical key requires distinct checked ADC terms: '+key)
                channels.add(channel)
                resolved_terms.append(_adc_term(document,facts,read,key,dict(kind='adc',**term)))
        if not channels:
            raise ValueError('Physical key requires distinct checked ADC terms: '+key)
        return dict(terms=resolved_terms,expected_result=wire['expected_result'])
    if wire['kind'] != 'adc':
        raise ValueError('Physical key has no ADC input: ' + key)
    return _adc_term(document,facts,read,key,wire)


def _resolve_interval_bounds(document, facts, read, interval, witness):
    bounds = [interval[k] for k in ('lower', 'upper')]
    if interval['kind'] == 'configuration_u16':
        declared = (declared_nand_configuration(document['firmware_id'])
                    if document.get('firmware_id') else (None, None))
        if declared[0] is not None:
            # The cold board's configuration RAM is still zero when a boot chord
            # holds its key, so resolve the band from the same declared NAND
            # image the stock firmware loads.
            image, declaration = declared
            if any(offset < 0 or offset + 2 > len(image) for offset in bounds):
                raise ValueError('Calibration bound escapes the NAND configuration image')
            witness['calibration_source'] = dict(
                kind='nand-configuration', offset=declaration['offset'],
                size=declaration['size'], sha256=declaration['sha256'])
            witness.setdefault('calibration_reads', []).extend(
                dict(offset=offset, data=image[offset:offset + 2].hex()) for offset in bounds)
            bounds = [int.from_bytes(image[offset:offset + 2], 'little') for offset in bounds]
        else:
            location = facts['cfgdata_location']['value']
            base = location['address']
            if location['kind'] == 'pointer':
                pointer=bytes(read(base,4))
                if len(pointer)!=4:raise ValueError('Short calibration pointer read')
                base = int.from_bytes(pointer, 'little')
            elif location['kind'] != 'direct':
                raise ValueError('Unknown calibration location')
            reads = [dict(address=base + offset, data=bytes(read(base + offset, 2)).hex())
                     for offset in bounds]
            if any(len(row['data'])!=4 for row in reads):
                raise ValueError('Short calibration bound read')
            witness.setdefault('calibration_reads', []).extend(reads)
            bounds = [int.from_bytes(bytes.fromhex(row['data']), 'little') for row in reads]
    elif interval['kind'] != 'literal':
        raise ValueError('Unknown physical key ADC interval')
    return bounds


def _adc_term(document,facts,read,key,wire):
    if wire.get('conditions_unresolved') or 'intervals' in wire:
        raise ValueError('Physical key requires one resolved ADC band: '+key)
    interval = wire['interval']
    witness = dict(control=key, input=wire)
    bounds = _resolve_interval_bounds(document, facts, read, interval, witness)
    low, high = bounds
    levels = facts.get('controls', {}).get('value', {}).get('analog_levels', 1024)
    unless = interval.get('unless') or []
    if not unless:
        if not 0 <= low < high < levels - 1:
            raise ValueError('Physical key calibration is not a bounded pressed ADC level')
        return dict(channel=wire['channel'], sample=(low + high) // 2, bounds=bounds, witness=witness)
    if not 0 <= low <= high < levels:
        raise ValueError('Physical key calibration is not a bounded pressed ADC level')
    exclusions = []
    spans = [(low, high)]
    for excluded in unless:
        ex_lo, ex_hi = _resolve_interval_bounds(document, facts, read, excluded, witness)
        if not 0 <= ex_lo <= ex_hi < levels:
            raise ValueError('Physical key calibration is not a bounded pressed ADC level')
        exclusions.append([ex_lo, ex_hi])
        next_spans = []
        for lo, hi in spans:
            if ex_hi < lo or ex_lo > hi:
                next_spans.append((lo, hi))
            else:
                if lo < ex_lo:
                    next_spans.append((lo, ex_lo - 1))
                if ex_hi < hi:
                    next_spans.append((ex_hi + 1, hi))
        spans = next_spans
    if not spans:
        raise ValueError('Physical key calibration excludes every pressed ADC level')
    if any(lo <= levels - 1 <= hi for lo, hi in spans):
        sample = levels - 1
    else:
        lo, hi = max(spans, key=lambda span: span[1] - span[0])
        sample = (lo + hi) // 2
    return dict(channel=wire['channel'], sample=sample, bounds=bounds, exclusions=exclusions, witness=witness)


def with_scanner_controls(document, plan, *, keys=('UP', 'DOWN', 'LEFT', 'RIGHT')):
    """Complete missing EXR II keys from checked literal ADC rows and GPIO comparison code.

    The manual body catalog can omit selector directions. This host controller
    uses the stock scanner vocabulary without adding guessed body wiring.
    """
    from copy import deepcopy
    import hashlib
    from tools import firmware_registry
    from .locators.firmware_image import FirmwareImage
    names = keys
    controls = document['facts']['controls']['value']['controls']
    existing = {key for control in controls.values() for key, wires in (control.get('input') or {}).items()
                if len(wires) == 1 and (wires[0]['kind'] == 'adc' or 'active_level' in wires[0])}
    missing = set(names) - existing
    if not missing:
        return document
    entry = firmware_registry.load(document['firmware_id'])
    if entry['generation']['processor'] != 'EXR Processor II':
        raise ValueError('Missing controls require a checked physical/UI translation')
    scan = plan['physical_inputs']
    image = FirmwareImage(document['firmware_id'])
    source = image.read(scan['base'], scan['count'] * scan['stride'])
    if hashlib.sha256(source).hexdigest() != scan['source_sha256']:
        raise ValueError('Physical key scanner differs from checked firmware bytes')
    result = deepcopy(document)
    for control in result['facts']['controls']['value']['controls'].values():
        for name in missing:
            (control.get('input') or {}).pop(name, None)
    vocabulary = {row['name']: row['event'] for row in document['facts']['debug_keys']['value']}
    for name in sorted(missing):
        rows = [row for row in scan['rows'] if row['physical'] == vocabulary[name]
                and row['kind'] in (0,2) and not row['flags'] & 1]
        if len(rows) != 1:
            raise ValueError('Physical key lacks one literal scanner row: '+name)
        row = rows[0]
        from .locators.control_inputs import record
        offset = row['address'] - scan['base']
        if (offset < 0 or offset % scan['stride'] or offset >= len(source)
                or record(image, row['address'], scan['stride']) != row):
            raise ValueError('Physical key row differs from checked scanner bytes: '+name)
        proof = dict(address=row['address'], source_sha256=scan['source_sha256'])
        observed = dict(address=row['address'], stride=scan['stride'],
            **{field:row[field] for field in ('physical','kind','source','lower','upper')})
        if row['kind'] == 0:
            wire = dict(kind='adc', channel=row['source'],
                interval=dict(kind='literal', lower=row['lower'], upper=row['upper']), scanner_proof=proof,
                scanner_record=observed)
        else:
            from .locators.control_inputs import inline_gpio_sampler
            sampler = scan.get('gpio_sampler')
            if (sampler is None or inline_gpio_sampler(image, sampler['address']) != sampler
                    or row['upper'] not in (0,1) or row['source'] == 0xffffffff):
                raise ValueError('Physical GPIO key lacks its checked literal comparison: '+name)
            wire = dict(kind='gpio', port=row['source'] >> 16, pin=row['source'] & 0xffff,
                        active_level=row['upper'], scanner_proof=proof, active_level_proof=sampler,
                        scanner_record=observed)
        result['facts']['controls']['value']['controls']['physical_'+name.lower()] = dict(input={name:[wire]})
    return result


class PhysicalKeyTransport(BodyKeys):
    scanned_contacts = True

    def __init__(self, board, document, *, on_progress=None, instruction_limit=300_000_000, state_ready=None):
        if type(instruction_limit) is not int or instruction_limit <= 0:
            raise ValueError('Physical key execution requires a positive instruction budget')
        self.board = board
        self.document = document
        self.on_progress = on_progress
        self.state_ready = state_ready
        self.ceiling = board.instructions + instruction_limit
        self.events = []
        if hasattr(board, 'press_key'):
            return
        controls = document['facts']['controls']['value']['controls']
        bindings = {key:key for control in controls.values() for key in (control.get('input') or {})}
        super().__init__(board, document, bindings, resolve_adc=adc_input)

    def monotonic(self):
        return self.board.virtual_ticks / 12_000_000

    async def read(self, address, size):
        return bytes(self.board.read_memory(address, size))

    def _progress(self, board):
        if board.instructions >= self.ceiling:
            raise RuntimeError('Physical menu probe exhausted its instruction budget')
        if self.on_progress is not None:
            self.on_progress(board)

    async def sleep(self, seconds):
        from .emulator_target import advance_ticks
        if not math.isfinite(seconds) or seconds < 0:
            raise ValueError('Physical key delay must be finite and nonnegative')
        advance_ticks(self.board, math.ceil(seconds * 12_000_000), on_progress=self._progress)

    async def key(self, name, pressed):
        if hasattr(self.board, 'press_key'):
            self.board.press_key(name, pressed)
            self._progress(self.board)
            return
        self.set_key(name, pressed)
        self.wait_until(lambda: self.scanner_observed(name, pressed), timeout=1)

    def wait_until(self, predicate, *, timeout=15):
        from .emulator_target import advance
        deadline = self.board.virtual_ticks + math.ceil(timeout * 12_000_000)
        advance(self.board, max(1, self.ceiling-self.board.instructions), on_progress=self._progress,
                stop_when=predicate, pause_at_tick=deadline)
        if not predicate():
            raise RuntimeError('Physical input did not reach its expected state before the deadline')

    async def wait_state(self, remote, *, expected, timeout):
        completed = settled_state(lambda: remote.observe(self.board.read_memory), expected,
                                  self.state_ready)
        self.wait_until(completed, timeout=timeout)
        return completed.observed


def settled_state(observe, expected, ready=None):
    """Predicate for a UI postcondition observed at two consecutive execution stops.

    Execution stops at arbitrary instructions, so one observation can land
    inside a stock handler that has written some fields and not yet others
    (menu open sets the active flag, clears the cursor, then restores the
    saved row). The same state at the next stop is past that handler.
    """
    def completed():
        observed = observe()
        stable = observed == completed.observed
        completed.observed = observed
        return (stable and not observed['pending_mode'] and (expected is None or expected(observed))
                and (ready is None or ready()))
    completed.observed = None
    return completed
