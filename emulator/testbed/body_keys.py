"""External body key levels resolved from located firmware input facts.

This is a host input driver, not a peripheral. Firmware addresses are read only
for calibration witnesses; no guest state, IRQ or callback is synthesized.
"""
from copy import deepcopy
from collections.abc import Mapping
import json
from itertools import product
from math import prod


def _conjunction_terms(resolved, analog_levels=1024):
    raw_terms = resolved.get('terms', [resolved])
    if (not 1 <= len(raw_terms) <= 12
            or type(resolved.get('expected_result', 1)) is not int
            or resolved.get('expected_result', 1) not in (0, 1)):
        raise ValueError('Physical key ADC terms are invalid')
    adc_terms = []
    gpio_terms = []
    channels = set()
    pins = set()
    for term in raw_terms:
        if term.get('kind') == 'gpio' or 'port' in term:
            port, pin, level = (term.get(k) for k in ('port', 'pin', 'active_level'))
            if (any(type(v) is not int or not 0 <= v < 16 for v in (port, pin))
                    or type(level) is not int or level not in (0, 1)
                    or (port, pin) in pins):
                raise ValueError('Physical key GPIO terms are invalid')
            pins.add((port, pin))
            gpio_terms.append(term)
        else:
            channel = term.get('channel')
            if type(channel) is not int or not 0 <= channel < 12 or channel in channels:
                raise ValueError('Physical key ADC terms are invalid')
            low, high = term['bounds']
            if any(type(v) is not int for v in (low, high)) or not 0 <= low <= high < analog_levels:
                raise ValueError('Physical key ADC bounds are invalid')
            for ex_lo, ex_hi in term.get('exclusions', ()):
                if any(type(v) is not int for v in (ex_lo, ex_hi)) or not 0 <= ex_lo <= ex_hi < analog_levels:
                    raise ValueError('Physical key ADC bounds are invalid')
            channels.add(channel)
            adc_terms.append(term)
    if not adc_terms and not gpio_terms:
        raise ValueError('Physical key ADC terms are invalid')
    return adc_terms, gpio_terms


def _adc_term_active(term, sample):
    low, high = term['bounds']
    if not low <= sample <= high:
        return False
    return not any(ex_lo <= sample <= ex_hi for ex_lo, ex_hi in term.get('exclusions', ()))


def _adc_active(resolved, samples, gpio_levels=None, analog_levels=1024):
    adc_terms, gpio_terms = _conjunction_terms(resolved, analog_levels)
    gpio = gpio_levels or {}
    adc_ok = all(_adc_term_active(t, samples[t['channel']]) for t in adc_terms)
    gpio_ok = all(gpio[(t['port'], t['pin'])] == t['active_level'] for t in gpio_terms)
    return (adc_ok and gpio_ok) == bool(resolved.get('expected_result', 1))


def _adc_levels(selected, rivals, samples, gpio_levels=None, analog_levels=1024):
    """Search interval cells and GPIO contacts, retaining unchanged levels whenever possible."""
    adc_terms, gpio_terms = _conjunction_terms(selected, analog_levels)
    channels = [t['channel'] for t in adc_terms]
    pins = [(t['port'], t['pin']) for t in gpio_terms]
    gpio = dict(gpio_levels or {})
    choices = []
    for term in adc_terms:
        channel = term['channel']
        cuts = {0, analog_levels}
        for source in [selected, *rivals]:
            for other in _conjunction_terms(source, analog_levels)[0]:
                if other['channel'] == channel:
                    low, high = other['bounds']
                    cuts.update((low, high + 1))
                    for ex_lo, ex_hi in other.get('exclusions', ()):
                        cuts.update((ex_lo, ex_hi + 1))
        cuts = sorted(cuts)
        values = {samples[channel], term['sample']}
        values.update((lo + hi - 1) // 2 for lo, hi in zip(cuts, cuts[1:]))
        choices.append(sorted(values))
    for _ in pins:
        choices.append([0, 1])
    if prod(map(len, choices)) > 4096:
        raise ValueError('Physical ADC composition exceeds the checked search bound')
    best = None
    score = None
    n_adc = len(channels)
    for values in product(*choices):
        adc_vals = values[:n_adc]
        gpio_vals = values[n_adc:]
        candidate = list(samples)
        for channel, value in zip(channels, adc_vals):
            candidate[channel] = value
        candidate_gpio = dict(gpio)
        for pin, value in zip(pins, gpio_vals):
            candidate_gpio[pin] = value
        if (not _adc_active(selected, candidate, candidate_gpio, analog_levels)
                or any(_adc_active(r, candidate, candidate_gpio, analog_levels) for r in rivals)):
            continue
        changed = (sum(samples[c] != v for c, v in zip(channels, adc_vals))
                   + sum(gpio[p] != v for p, v in zip(pins, gpio_vals)))
        distance = (sum(abs(samples[c] - v) for c, v in zip(channels, adc_vals))
                    + sum(abs(gpio[p] - v) for p, v in zip(pins, gpio_vals)))
        rank = (changed, distance, values)
        # Preserve the established midpoint choice for a single isolated ADC band.
        if len(adc_terms) == 1 and not gpio_terms and not rivals:
            rank = (adc_vals != (adc_terms[0]['sample'],), 0, values)
        if score is None or rank < score:
            best = (candidate, candidate_gpio)
            score = rank
    if best is None:
        raise ValueError('Physical ADC level asserts competing body keys')
    return best


def _ordered_encoder_pin_identity(pins):
    if not isinstance(pins, (list, tuple)) or len(pins) != 2:
        return None
    identity = []
    for pin in pins:
        if (not isinstance(pin, Mapping) or set(pin) != {'port', 'pin'}
                or type(pin['port']) is not int or not 0 <= pin['port'] < 16
                or type(pin['pin']) is not int or not 0 <= pin['pin'] < 16):
            return None
        identity.append((pin['port'], pin['pin']))
    if identity[0] == identity[1]:
        return None
    return tuple(identity)


class BodyKeys:
    def __init__(self, board, document, bindings, *, resolve_adc):
        if (not isinstance(bindings, dict) or not bindings
                or any(not isinstance(k,str) or not k or not isinstance(v,str) or not v
                       for k,v in bindings.items())):
            raise ValueError('Body keys require explicit role-to-control bindings')
        self.board, self.document, self.bindings = board, document, dict(bindings)
        self.resolve_adc = resolve_adc
        self.inputs = {}
        for control in document['facts']['controls']['value']['controls'].values():
            for key,wires in (control.get('input') or {}).items():
                self.inputs.setdefault(key, {})
                for wire in wires:
                    self.inputs[key][json.dumps(wire,sort_keys=True)] = wire
        self.inputs = {key:list(wires.values()) for key,wires in self.inputs.items()}
        self.pressed = None
        self.events = []
        self._encoder_queued_until = {}

    def _device(self, name):
        devices = [d for d in getattr(self.board, 'devices', ()) if type(d).__name__ == name]
        if not devices:
            return None
        if len(devices) != 1:
            raise ValueError('Body key input requires exactly one '+name)
        return devices[0]

    def _input_node(self, kind):
        if not hasattr(self, '_input_nodes'):
            self._input_nodes = json.loads(self.board.native.input_graph())['devices']['nodes']
        names = [node['name'] for node in self._input_nodes if (node.get('model') or {}).get('kind') == kind]
        if len(names) != 1:
            raise ValueError('Physical key requires one native input node of kind ' + kind)
        return names[0]

    def _adc_samples(self):
        if device := self._device('PowerInputs'):
            return device.adc_samples
        return self.board.native.adc_samples(self._input_node('adc'))

    def _set_adc(self, samples, source):
        if device := self._device('PowerInputs'):
            device.set_adc_samples(samples, source=source)
        else:
            self.board.native.set_adc_samples(self._input_node('adc'), samples)

    def _gpio_level(self, port, pin):
        if device := self._device('BootInputs'):
            return device.gpio_input_pin(port, pin)
        return int(self.board.native.gpio_level(self._input_node('gpio'), port, pin))

    def _set_gpio(self, port, pin, level, source):
        if device := self._device('BootInputs'):
            device.set_gpio_input_pin(port, pin, level, source=source)
        else:
            self.board.native.gpio_input(self._input_node('gpio'), port, pin, bool(level))

    def scanner_observed(self, name, pressed):
        """Observe the stock scanner's stable contact bit without changing it."""
        key = self.bindings.get(name)
        wires = self.inputs.get(key, [])
        scanner = self.document['facts']['controls']['value'].get('input_readers', {}).get('scanner', {})
        if len(wires) != 1 or 'scanner_record' not in wires[0]:
            raise ValueError('Physical key has no checked scanner record: ' + name)
        row = wires[0]['scanner_record']
        stable=scanner.get('stable_offset')
        if (row['stride'],stable) not in ((28,21),(32,25)):
            raise ValueError('Physical key has no supported scanner observation: ' + name)
        read = self.board.read_memory
        base = row['address']
        width=2 if row['stride']==28 else 4
        expected = row['source'].to_bytes(4, 'little') + row['lower'].to_bytes(width, 'little') + row['upper'].to_bytes(width, 'little')
        return (bytes(read(base, 4)) == row['physical'].to_bytes(4, 'little')
                and bytes(read(base + 9, 1)) == bytes([row['kind']])
                and bytes(read(base + 12, len(expected))) == expected
                and bytes(read(base + stable, 1)) == bytes([int(pressed)]))

    def set_key(self, name, pressed):
        if type(pressed) is not bool:
            raise ValueError('Physical key state must be boolean')
        if not pressed:
            held = self.pressed
            if held is None or held['name'] != name:
                raise ValueError('Physical key release does not match its press')
            wire, event, value = held['wire'], held['event'], held['previous']
            if wire['kind'] in ('adc','adc_conjunction'):
                if wire['kind']=='adc':
                    samples = list(self._adc_samples())
                    samples[event['channel']] = value
                    self._set_adc(samples, 'stock physical '+held['control']+' release')
                elif isinstance(value, dict) and 'gpio' in value:
                    for (port, pin), previous in value['gpio'].items():
                        self._set_gpio(port, pin, previous, 'stock physical '+held['control']+' release')
                    samples = list(self._adc_samples())
                    for channel, previous in value['adc'].items():
                        samples[channel] = previous
                    self._set_adc(samples, 'stock physical '+held['control']+' release')
                else:
                    samples = list(self._adc_samples())
                    for channel,previous in value.items():samples[channel]=previous
                    self._set_adc(samples, 'stock physical '+held['control']+' release')
            else:
                self._set_gpio(event['port'], event['pin'], value, 'stock physical '+held['control']+' release')
            self.pressed = None
            self._event(name,held['control'],False,value,wire,event)
            return
        key = self.bindings.get(name)
        wires = self.inputs.get(key)
        if not isinstance(wires,list) or len(wires) != 1 or wires[0].get('conditions_unresolved'):
            raise ValueError('Physical key lacks one checked body input: '+str(name))
        wire = wires[0]
        if self.pressed is not None:
            raise ValueError('Physical key transport already holds a key')
        resolved = None
        if wire['kind'] in ('adc','adc_conjunction'):
            if wire['kind']=='adc' and wire.get('interval',{}).get('kind') not in ('literal','configuration_u16'):
                raise ValueError('Physical key lacks one checked ADC band: '+name)
            analog_levels = self.document['facts']['controls']['value'].get('analog_levels', 1024)
            resolved = self.resolve_adc(self.document,self.board.read_memory,key)
            adc_terms, gpio_terms = _conjunction_terms(resolved, analog_levels)
            channels = {t['channel'] for t in adc_terms}
            pins = {(t['port'], t['pin']) for t in gpio_terms}
            samples = list(self._adc_samples())
            if len(samples) != 12:
                raise ValueError('Body key input requires twelve ADC samples')
            rivals=[]
            rival_pins=set(pins)
            for other,others in self.inputs.items():
                if other==key:continue
                for candidate in others:
                    ckind=candidate.get('kind')
                    if ckind in ('adc','adc_conjunction'):
                        peer_terms=candidate.get('terms',[]) if ckind=='adc_conjunction' else [candidate]
                        peer_channels={t.get('channel') for t in peer_terms if 'channel' in t}
                        peer_pins={(t.get('port'),t.get('pin')) for t in peer_terms if t.get('kind')=='gpio' or 'port' in t}
                        if (channels & peer_channels) or (pins & peer_pins):
                            if candidate.get('conditions_unresolved') or len(others)!=1:
                                raise ValueError('Competing physical ADC input is unresolved')
                            rival_resolved=self.resolve_adc(self.document,self.board.read_memory,other)
                            _, rival_gpio = _conjunction_terms(rival_resolved, analog_levels)
                            rival_pins.update((t['port'], t['pin']) for t in rival_gpio)
                            rivals.append(rival_resolved)
                    elif ckind == 'gpio' and (candidate.get('port'), candidate.get('pin')) in pins:
                        if candidate.get('conditions_unresolved') or len(others) != 1:
                            raise ValueError('Competing physical GPIO input is unresolved')
                        rivals.append(dict(terms=[dict(kind='gpio', port=candidate['port'],
                                                       pin=candidate['pin'],
                                                       active_level=candidate['active_level'])],
                                           expected_result=1))
            gpio_levels = {pin: self._gpio_level(*pin) for pin in sorted(rival_pins)}
            if _adc_active(resolved, samples, gpio_levels, analog_levels):
                raise ValueError('Body input already holds the physical key: '+name)
            selected, selected_gpio = _adc_levels(resolved, rivals, samples, gpio_levels, analog_levels)
            if wire['kind']=='adc':
                channel=resolved['channel'];previous,value=samples[channel],selected[channel]
                event=dict(channel=channel,band=dict(wire['interval']),resolved_input=resolved)
                self._set_adc(selected, 'stock physical '+key+' press')
            elif pins:
                previous=dict(adc={c:samples[c] for c in sorted(channels)},
                              gpio={pin:gpio_levels[pin] for pin in sorted(pins)})
                value=dict(adc={c:selected[c] for c in sorted(channels)},
                           gpio={pin:selected_gpio[pin] for pin in sorted(pins)})
                event=dict(channels=sorted(channels),
                           pins=[dict(port=p, pin=n) for p, n in sorted(pins)],
                           resolved_input=resolved)
                self._set_adc(selected, 'stock physical '+key+' press')
                for port, pin in sorted(pins):
                    self._set_gpio(port, pin, selected_gpio[(port, pin)], 'stock physical '+key+' press')
            else:
                previous={c:samples[c] for c in sorted(channels)}
                value={c:selected[c] for c in sorted(channels)}
                event=dict(channels=sorted(channels),resolved_input=resolved)
                self._set_adc(selected, 'stock physical '+key+' press')
        elif wire['kind'] == 'gpio':
            port,pin,level = (wire.get(k) for k in ('port','pin','active_level'))
            if (any(type(v) is not int or not 0 <= v < 16 for v in (port,pin))
                    or type(level) is not int or level not in (0,1)):
                raise ValueError('GPIO key requires a located pin and active level: '+name)
            previous = self._gpio_level(port, pin)
            if previous == level:
                raise ValueError('Body input already holds the physical key: '+name)
            value = level
            self._set_gpio(port, pin, value, 'stock physical '+key)
            event = dict(port=port,pin=pin,active_level=level)
        else:
            raise ValueError('Unsupported physical body input: '+str(wire['kind']))
        self.pressed = dict(name=name,control=key,previous=previous,wire=deepcopy(wire),event=deepcopy(event))
        self._event(name,key,True,value,wire,event)

    def rotate(self, name, signed_detents):
        """Queue checked native quadrature cycles for one named body control."""
        if not isinstance(name, str) or not name:
            raise ValueError('Physical dial requires a named body control')
        if type(signed_detents) is not int or signed_detents == 0 or abs(signed_detents) > 384:
            raise ValueError('Physical dial detents must be a nonzero signed count within the native cycle bound')
        if self.pressed is not None:
            raise ValueError('Physical dial cannot rotate while a contact key is held')

        controls = self.document['facts']['controls']['value'].get('controls', {})
        control = controls.get(name)
        if not isinstance(control, Mapping):
            raise ValueError('Physical dial has no checked body control: ' + name)
        actions = control.get('actions')
        inputs = control.get('input')
        if not isinstance(actions, Mapping) or not isinstance(inputs, Mapping):
            raise ValueError('Physical dial lacks checked direction actions and inputs: ' + name)

        wires = {}
        for action in ('decrease', 'increase'):
            declaration = actions.get(action)
            keys = declaration.get('keys') if isinstance(declaration, Mapping) else None
            if (not isinstance(keys, list) or not keys
                    or any(not isinstance(key, str) or not key for key in keys)):
                raise ValueError('Physical dial lacks one checked ' + action + ' action: ' + name)
            candidates = []
            for key in keys:
                found = inputs.get(key)
                if not isinstance(found, list) or not found:
                    raise ValueError('Physical dial direction has no located electrical input: ' + name)
                candidates.extend(found)
            unique = {json.dumps(wire, sort_keys=True): wire for wire in candidates
                      if isinstance(wire, Mapping)}
            if len(unique) != 1 or len(unique) != len({json.dumps(wire, sort_keys=True) for wire in candidates}):
                raise ValueError('Physical dial direction does not resolve to one checked input: ' + name)
            wire = next(iter(unique.values()))
            pins = wire.get('pins')
            if (wire.get('kind') != 'gpio_quadrature' or wire.get('conditions_unresolved')
                    or not isinstance(wire.get('connection_id'), str) or not wire['connection_id']
                    or type(wire.get('cycle_sign')) is not int or wire['cycle_sign'] not in (-1, 1)
                    or _ordered_encoder_pin_identity(pins) is None):
                raise ValueError('Physical dial lacks one resolved GPIO quadrature cycle: ' + name)
            wires[action] = wire

        decrease, increase = wires['decrease'], wires['increase']
        decrease_pin_identity = _ordered_encoder_pin_identity(decrease['pins'])
        increase_pin_identity = _ordered_encoder_pin_identity(increase['pins'])
        if (decrease['connection_id'] != increase['connection_id']
                or decrease_pin_identity != increase_pin_identity
                or decrease['cycle_sign'] != -increase['cycle_sign']):
            raise ValueError('Physical dial directions do not share ordered pins and opposite cycles: ' + name)

        profile = getattr(self.board, 'profile', None)
        profile_board = getattr(profile, 'board', None)
        declared = profile_board.get('encoders') if isinstance(profile_board, Mapping) else None
        if not isinstance(declared, (list, tuple)):
            raise ValueError('Selected board has no declared native encoder list')
        declarations = [row for row in declared
                        if isinstance(row, Mapping)
                        and isinstance(row.get('options'), Mapping)
                        and _ordered_encoder_pin_identity(row['options'].get('pins'))
                        == increase_pin_identity]
        if len(declarations) != 1:
            raise ValueError('Located dial pins do not select one declared board encoder: ' + name)
        options = declarations[0]['options']
        phase_ticks, rest_phase = options.get('phase_ticks'), options.get('rest_phase')
        if (type(phase_ticks) is not int or phase_ticks <= 0
                or type(rest_phase) is not int or not 0 <= rest_phase <= 3):
            raise ValueError('Declared native encoder schedule lacks a valid phase clock: ' + name)

        native = self.board.native
        try:
            graph = json.loads(native.input_graph())
        except (TypeError, ValueError) as error:
            raise ValueError('Native encoder input graph is unavailable') from error
        nodes = graph.get('devices', {}).get('nodes', []) if isinstance(graph, Mapping) else []
        if not isinstance(nodes, list):
            raise ValueError('Native encoder input graph has no device nodes')
        native_nodes = [node for node in nodes
                        if isinstance(node, Mapping)
                        and isinstance(node.get('model'), Mapping)
                        and node['model'].get('kind') == 'encoder'
                        and isinstance(node['model'].get('options'), Mapping)
                        and _ordered_encoder_pin_identity(node['model']['options'].get('pins'))
                        == increase_pin_identity]
        if len(native_nodes) != 1 or not isinstance(native_nodes[0].get('name'), str) or not native_nodes[0]['name']:
            raise ValueError('Located dial pins do not select one native encoder node: ' + name)
        node = native_nodes[0]
        native_options = node['model']['options']
        if (native_options.get('phase_ticks') != phase_ticks
                or native_options.get('rest_phase') != rest_phase):
            raise ValueError('Native encoder schedule differs from the selected board declaration: ' + name)

        now = self.board.virtual_ticks
        if type(now) is not int or not 0 <= now < 1 << 64:
            raise ValueError('Native encoder has no valid current phase clock')
        cycles = signed_detents * increase['cycle_sign']
        schedule_start = max(now, self._encoder_queued_until.get(node['name'], now))
        edge_count = abs(cycles) * 4
        duration = edge_count * phase_ticks
        if schedule_start + duration >= 1 << 64:
            raise ValueError('Native encoder schedule exceeds the phase clock range')
        schedule_end = schedule_start + duration

        native.encoder_cycles(node['name'], cycles)
        self._encoder_queued_until[node['name']] = schedule_end
        self.events.append(dict(
            kind='encoder_rotation', key=name, control=name,
            signed_detents=signed_detents, cycles=cycles,
            input={action: deepcopy(wires[action]) for action in ('decrease', 'increase')},
            native_schedule=dict(node=node['name'], pins=deepcopy(increase['pins']),
                phase_ticks=phase_ticks, rest_phase=rest_phase, edges=edge_count),
            queued_at_tick=now, start_tick=schedule_start,
            first_edge_tick=schedule_start + phase_ticks, end_tick=schedule_end,
            instructions=self.board.instructions, virtual_ticks=self.board.virtual_ticks))

    def _event(self,name,key,pressed,value,wire,event):
        self.events.append(dict(key=name,control=key,pressed=pressed,value=value,
            input=deepcopy(wire),instructions=self.board.instructions,virtual_ticks=self.board.virtual_ticks,**event))
