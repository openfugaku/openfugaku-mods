"""X-Processor Pro channel inputs selected from a body's physical-control and scanner catalogs.

The calibrated kind-1 ADC scanner rows include buttons and pad directions
(held, then released to the channel's rest level), positioned dials
(EV, shutter speed, drive) and the latching
auto mode selector lever, which move the channel to one position's band and
stay there. It reads the rows' runtime
U16 bounds from the configuration store the firmware itself scans (the word
named `lower` holds the low bound, `upper` the high one; they are never
reordered) and drives the graph board's external ADC input; it does not write
guest memory or synthesize firmware calls.

The kind-5 callback rows on channel 4 (rear dial push, AF-L, AE-L, Fn) use the
generated scanner conditions of their proved callback: a press band counts
only while none of the listed sibling rows is held, and a held row stays
active anywhere outside its exclusions. A press selects the band that leaves
every other row of the channel unchanged (the auto lever's current position),
and a release must return the channel to a level that releases the row.

The graph board's ADC node does not report its inputs, so the driver keeps the
current level of every channel itself, starting from the declared rest levels.

Buttons whose generated row reads one GPIO line directly (kind-2 rows with a `gpio`
electrical record on a declared single-signal connection, such as the X-T2's Fn, PLAY and
AE-L) are held at the line's active level and released to the other level.

A kind-5 callback row that reads plain ADC bands without scanner conditions (the X-Pro2's shutter
speed dial) is a positioned input like a kind-1 row. An `adc_index_difference` row reads one ring
against another (the X-Pro2's ISO ring around its shutter speed dial): the position is the ring's
band index less the dial's, so turning the dial carries the ring's ladder along and the ring's
position stays. Rows with a `gpio_contacts` record (the X-Pro2's focus stick) hold every line of
their connection at the row's levels and release them to the inactive levels.

The endless command dials rotate through their declared encoder connections:
each edge sequence is queued on the graph board's command-dial model at the
body's declared phase pace, and the firmware's own polling decodes it. This is
one firmware step per full Gray cycle; edges per physical detent are not
measured, so the driver never claims a detent count.
"""
import json
from collections.abc import Mapping


class XppAdcInputs:
    ADC_NODE = 'adc'
    GPIO_NODE = 'gpio'
    ADC_CHANNELS = 12
    ADC_MAX = 1023
    ENCODER_CYCLES = 384

    def __init__(self, board, controls, control_ids, cfgdata_location, levels, *, firmware_id, body_id,
                 connections=()):
        if (not isinstance(controls, Mapping) or controls.get('body_id') != body_id
                or not isinstance(controls.get('controls'), Mapping)):
            raise ValueError(f'ADC input requires the {body_id} physical-control catalog')
        if (not isinstance(control_ids, Mapping) or control_ids.get('firmware_id') != firmware_id
                or not isinstance(control_ids.get('inputs'), list)):
            raise ValueError(f'ADC input requires generated {firmware_id} control IDs')
        if not isinstance(cfgdata_location, Mapping):
            raise ValueError('ADC input requires the located runtime configuration address')
        if set(cfgdata_location) == {'kind', 'address'}:
            location = cfgdata_location
        elif (cfgdata_location.get('locator') == 'remote_menu.cfgdata_location'
                and isinstance(cfgdata_location.get('value'), Mapping)):
            location = cfgdata_location['value']
        else:
            raise ValueError('ADC input requires the located runtime configuration address')
        if (location.get('kind') not in ('pointer', 'direct')
                or type(location.get('address')) is not int
                or not 0 < location['address'] < 1 << 32):
            raise ValueError('Runtime configuration address is unsupported')
        self.board = board
        self.controls = controls['controls']
        self.rows = control_ids['inputs']
        self.location = dict(location)
        if (not isinstance(levels, (list, tuple)) or len(levels) != self.ADC_CHANNELS
                or any(type(value) is not int or not 0 <= value <= self.ADC_MAX for value in levels)):
            raise ValueError('ADC input requires twelve 10-bit rest levels')
        self.levels = list(levels)
        self._held = None
        self.connections = {}
        self.lines = {}
        self.encoders = {}
        self.contacts = {}
        for connection in connections:
            signals = connection.get('signals') if isinstance(connection, Mapping) else None
            if (isinstance(signals, list) and len(signals) > 1
                    and all(isinstance(signal, Mapping) and signal.get('kind') == 'gpio'
                            and type(signal.get('active_level')) is bool
                            and type(signal.get('port')) is int and 0 <= signal['port'] < 16
                            and type(signal.get('pin')) is int and 0 <= signal['pin'] < 16
                            for signal in signals)):
                self.contacts[connection['id']] = [(signal['port'], signal['pin'], signal['active_level'])
                                                   for signal in signals]
            if (isinstance(signals, list) and len(signals) == 1 and isinstance(signals[0], Mapping)
                    and signals[0].get('kind') == 'adc' and type(signals[0].get('channel')) is int):
                self.connections[connection['id']] = signals[0]['channel']
            elif (isinstance(signals, list) and len(signals) == 1 and isinstance(signals[0], Mapping)
                    and signals[0].get('kind') == 'gpio' and type(signals[0].get('active_level')) is bool
                    and type(signals[0].get('port')) is int and 0 <= signals[0]['port'] < 16
                    and type(signals[0].get('pin')) is int and 0 <= signals[0]['pin'] < 16):
                self.lines[connection['id']] = (signals[0]['port'], signals[0]['pin'], signals[0]['active_level'])
            elif (isinstance(signals, list) and len(signals) == 2
                    and all(isinstance(signal, Mapping) and signal.get('kind') == 'gpio'
                            and signal.get('active_level') is True
                            and type(signal.get('port')) is int and 0 <= signal['port'] < 16
                            and type(signal.get('pin')) is int and 0 <= signal['pin'] < 16
                            for signal in signals)):
                self.encoders[connection['id']] = [(signal['port'], signal['pin'])
                                                   for signal in signals]

    def _read(self, address, size):
        if (type(address) is not int or type(size) is not int or size <= 0
                or address <= 0 or address + size > 1 << 32):
            raise ValueError('ADC calibration read is outside the address space')
        data = bytes(self.board.read_memory(address, size, 0))
        if len(data) != size:
            raise ValueError('Truncated ADC calibration read')
        return data

    def _configuration_base(self):
        address = self.location['address']
        if self.location['kind'] == 'pointer':
            address = int.from_bytes(self._read(address, 4), 'little')
        if type(address) is not int or not 0 < address < 1 << 32:
            raise ValueError('Runtime configuration pointer is null or invalid')
        return address

    def _binding(self, control_id, position_id):
        """Resolve the catalog target and its generated row selector."""
        if not isinstance(control_id, str) or not control_id:
            raise ValueError('Control ID must be nonempty text')
        control = self.controls.get(control_id)
        behavior = control.get('behavior') if isinstance(control, Mapping) else None
        if not isinstance(behavior, Mapping):
            raise ValueError('Control has no declared input behavior: ' + control_id)
        target_id = control_id
        if behavior.get('kind') == 'button':
            if position_id is not None:
                raise ValueError('Button input does not take a position ID')
            binding = behavior.get('press')
        elif behavior.get('kind') == 'pad':
            directions = behavior.get('directions')
            if not isinstance(position_id, str) or not isinstance(directions, Mapping):
                raise ValueError('Pad input requires a declared direction')
            binding = directions.get(position_id)
            target_id = f'{control_id}.{position_id}'
        elif behavior.get('kind') == 'dial' and position_id is None and behavior.get('press') is not None:
            # A pushable dial's press is its own input, independent of the dial's motion.
            binding = behavior['press']
        elif behavior.get('kind') == 'dial':
            motion = behavior.get('motion')
            positions = motion.get('positions') if isinstance(motion, Mapping) else None
            if (not isinstance(motion, Mapping) or motion.get('kind') != 'positions'
                    or not isinstance(position_id, str) or not isinstance(positions, list)):
                raise ValueError('Dial input requires a declared position ID')
            matches = [position for position in positions
                       if isinstance(position, Mapping) and position.get('id') == position_id]
            if len(matches) != 1 or matches[0].get('asserted') is not True:
                raise ValueError('Dial position has no single asserted input: ' + position_id)
            binding = matches[0].get('key')
        elif behavior.get('kind') == 'lever' and type(behavior.get('momentary')) is bool:
            # Each position is one asserted scanner input: held by a latching lever as a dial
            # position, pressed and released by a sprung one.
            positions = behavior.get('positions')
            matches = [position for position in positions or ()
                       if isinstance(position, Mapping) and position.get('id') == position_id]
            if len(matches) != 1 or matches[0].get('asserted') is not True:
                raise ValueError('Lever position has no single asserted input: ' + str(position_id))
            binding = matches[0].get('key')
        else:
            raise ValueError('Input supports declared buttons, pad directions, positioned dials and levers only')
        if isinstance(binding, Mapping):
            name = binding.get('name')
            if binding.get('kind') == 'debug_key' and isinstance(name, str) and name:
                return target_id, 'debug_key', name
            row_id = binding.get('row')
            if (binding.get('kind') == 'scanner_row' and isinstance(row_id, str)
                    and row_id.startswith('row-') and row_id[4:].isdecimal()):
                return target_id, 'id', row_id
        raise ValueError('Control selection lacks a declared debug key or scanner row: ' + control_id)

    def _plain_bands(self, row, base):
        """(channel, bands) of a kind-5 row whose callback only compares one ADC sample with its bands.

        One position can own several bands (the X-Pro2 shutter speed dial's B and A)."""
        electrical = row.get('electrical')
        if (not isinstance(electrical, Mapping) or electrical.get('kind') != 'adc'
                or electrical.get('callback') is None or electrical.get('expected_result') != 1):
            return None
        intervals = electrical.get('intervals') or ()
        if not intervals or any('when' in interval or 'unless' in interval for interval in intervals):
            return None
        channel = self.connections.get(electrical.get('connection_id'))
        if channel is None or not 0 <= channel < self.ADC_CHANNELS:
            raise ValueError('Callback ADC row names no single-channel body connection')
        bands = [self._interval_bounds(interval, base) for interval in intervals]
        if any(not 0 <= low <= high <= self.ADC_MAX for low, high in bands):
            raise ValueError('Callback ADC band is empty or outside the 10-bit sample range')
        return channel, bands

    def _row(self, control_id, position_id):
        target_id, field, value = self._binding(control_id, position_id)
        matches = [row for row in self.rows
                   if isinstance(row, Mapping)
                   and row.get('target') == dict(kind='control', control_id=target_id)
                   and row.get(field) == value]
        # A debug-key row without a scanner record names the same key; it carries no input.
        matches = [row for row in matches if row.get('scanner') is not None] or matches
        if len(matches) != 1:
            raise ValueError('Control binding does not select one generated scanner row: '
                             + target_id + '/' + value)
        row = matches[0]
        scanner = row.get('scanner')
        witness = scanner.get('witness') if isinstance(scanner, Mapping) else None
        if not isinstance(witness, Mapping):
            raise ValueError('Selected input has no generated scanner witness')
        if (witness.get('input_kind') == 'kind_5'
                and (plain := self._plain_bands(row, self._configuration_base())) is not None):
            return row, witness, plain[0]
        if witness.get('input_kind') != 'kind_1':
            raise ValueError('ADC input supports kind_1 rows only; found '
                             + str(witness.get('input_kind')))
        channel, lower, upper = (witness.get(key) for key in ('source', 'lower', 'upper'))
        if type(channel) is not int or not 0 <= channel < self.ADC_CHANNELS:
            raise ValueError('Kind_1 scanner row has an invalid ADC channel')
        # The scanner stores 32-bit offsets to aligned 16-bit calibration values.
        if (any(type(offset) is not int or not 0 <= offset <= 0xfffffffe or offset & 1
                for offset in (lower, upper))):
            raise ValueError('Kind_1 scanner row has invalid configuration offsets')
        if type(row.get('event')) is not int or type(scanner.get('index')) is not int:
            raise ValueError('Selected scanner row lacks its event or index')
        if field == 'id' and value != f"row-{scanner['index']}":
            raise ValueError('Selected scanner row ID differs from its index')
        return row, witness, channel

    def _bounds(self, witness, base):
        offsets = (witness['lower'], witness['upper'])
        low, high = (int.from_bytes(self._read(base + offset, 2), 'little') for offset in offsets)
        if not 0 <= low <= high <= self.ADC_MAX:
            raise ValueError('Runtime ADC interval is empty or outside the 10-bit sample range')
        return low, high

    def interval(self, control_id, position_id=None):
        """Resolve one declared ADC interval without changing input state."""
        row, witness, channel = self._row(control_id, position_id)
        base = self._configuration_base()
        bands = (self._plain_bands(row, base)[1] if witness.get('input_kind') == 'kind_5'
                 else [self._bounds(witness, base)])
        competitors = []
        for other in self.rows:
            if not isinstance(other, Mapping) or other.get('id') == row.get('id'):
                continue
            scanner = other.get('scanner')
            candidate = scanner.get('witness') if isinstance(scanner, Mapping) else None
            if not isinstance(candidate, Mapping):
                continue
            kind = candidate.get('input_kind')
            if kind == 'kind_5':
                plain = self._plain_bands(other, base)
                if plain is None or plain[0] != channel:
                    continue
                other_bands = plain[1]
            elif candidate.get('source') != channel:
                continue
            elif kind == 'kind_0':
                raise ValueError('ADC channel also has an unsupported kind_0 row')
            elif kind != 'kind_1':
                continue
            else:
                other_bands = [self._bounds(candidate, base)]
            if any(max(band[0], rival[0]) <= min(band[1], rival[1]) for band in bands for rival in other_bands):
                raise ValueError('Calibrated ADC rows overlap on channel '
                                 + str(channel))
            competitors += other_bands
        return dict(control_id=control_id, position_id=position_id, debug_key=row['debug_key'],
                    event=row['event'], physical_key=witness.get('physical_key'),
                    scanner_index=row['scanner']['index'], channel=channel,
                    bounds=bands[0], bands=bands, competitors=competitors)

    def _inside(self, level, bounds):
        return bounds[0] <= level <= bounds[1]

    def _gpio_row(self, control_id, position_id=None):
        """(row, (port, pin, active level)) when the button's or sprung lever position's selected row
        reads one GPIO line directly."""
        target_id, field, value = self._binding(control_id, position_id)
        matches = [row for row in self.rows
                   if isinstance(row, Mapping)
                   and row.get('target') == dict(kind='control', control_id=target_id)
                   and row.get(field) == value]
        if len(matches) != 1:
            return None
        electrical = matches[0].get('electrical')
        if (not isinstance(electrical, Mapping) or electrical.get('kind') != 'gpio'
                or electrical.get('scanner') != dict(kind='direct')):
            return None
        line = self.lines.get(electrical.get('connection_id'))
        if line is None:
            raise ValueError('GPIO row names no single-signal body connection')
        if electrical.get('expected_level') is not line[2]:
            raise ValueError('GPIO row and body connection disagree on the active level')
        scanner = matches[0].get('scanner')
        witness = scanner.get('witness') if isinstance(scanner, Mapping) else None
        if (not isinstance(witness, Mapping) or witness.get('input_kind') != 'kind_2'
                or type(witness.get('physical_key')) is not int or type(scanner.get('index')) is not int
                or type(matches[0].get('event')) is not int):
            raise ValueError('GPIO row lacks its kind-2 scanner witness, event or index')
        return matches[0], line

    def _contact_row(self, control_id, position_id):
        """(row, ((port, pin, active level, row level), ...)) when the selected row reads a set of GPIO contacts."""
        target_id, field, value = self._binding(control_id, position_id)
        matches = [row for row in self.rows
                   if isinstance(row, Mapping)
                   and row.get('target') == dict(kind='control', control_id=target_id)
                   and row.get(field) == value
                   and (row.get('electrical') or {}).get('kind') == 'gpio_contacts']
        if len(matches) != 1:
            return None
        electrical = matches[0]['electrical']
        lines, levels = self.contacts.get(electrical.get('connection_id')), electrical.get('expected_levels')
        if (lines is None or not isinstance(levels, (list, tuple)) or len(levels) != len(lines)
                or any(type(level) is not bool for level in levels)):
            raise ValueError('GPIO contact row and body connection differ')
        witness = (matches[0].get('scanner') or {}).get('witness') or {}
        if type(witness.get('physical_key')) is not int or type(matches[0].get('event')) is not int:
            raise ValueError('GPIO contact row lacks its scanner witness or event')
        return matches[0], tuple((*line, level) for line, level in zip(lines, levels))

    def press(self, control_id, direction=None):
        """Hold a button or an ADC pad direction until `release` restores its input.

        A pad direction is named by `direction` or as ``pad.direction``, the name guides use."""
        if self._held is not None:
            raise ValueError('ADC input already holds a control')
        if direction is None and isinstance(control_id, str) and '.' in control_id:
            control_id, _, direction = control_id.partition('.')
        kind = self._binding_kind(control_id)
        sprung = kind == 'lever' and self.controls[control_id]['behavior'].get('momentary') is True
        if direction is not None and kind != 'pad' and not sprung:
            raise ValueError('Direction applies only to pad input')
        if kind != 'pad':
            selected = self._gpio_row(control_id, direction)
            if selected is not None:
                if kind not in ('button', 'dial') and not sprung:
                    raise ValueError('Press requires a button or a dial push')
                row, (port, pin, active) = selected
                self.board.native.xpp_gpio_input(self.GPIO_NODE, port, pin, active)
                self._held = dict(control_id=control_id, position_id=direction, debug_key=row['debug_key'],
                                  event=row['event'], physical_key=row['scanner']['witness']['physical_key'],
                                  scanner_index=row['scanner']['index'], gpio=(port, pin), active_level=active)
                return dict(self._held)
            if not sprung and self._conditional_row(control_id) is not None:
                return self._press_conditional(control_id)
        elif direction is not None and (selected := self._contact_row(control_id, direction)) is not None:
            row, lines = selected
            for port, pin, _, level in lines:
                self.board.native.xpp_gpio_input(self.GPIO_NODE, port, pin, level)
            self._held = dict(control_id=control_id, position_id=direction, debug_key=row['debug_key'],
                              event=row['event'], physical_key=row['scanner']['witness']['physical_key'],
                              scanner_index=row['scanner']['index'], contacts=lines)
            return dict(self._held)
        resolved = self.interval(control_id, direction)
        if kind not in ('button', 'pad'):
            raise ValueError('Press requires a button or pad direction; dials use set_position')
        low, high = resolved['bounds']
        previous = self.levels[resolved['channel']]
        if self._inside(previous, (low, high)):
            raise ValueError('ADC channel is already inside the selected interval')
        for other in resolved['competitors']:
            if self._inside(previous, other):
                raise ValueError('ADC channel is already inside another declared interval')
        sample = (low + high) // 2
        self.board.native.xpp_adc_input(self.ADC_NODE, resolved['channel'], sample)
        self.levels[resolved['channel']] = sample
        self._held = dict(**resolved, sample=sample, previous=previous)
        return dict(self._held)

    def release(self):
        if self._held is None:
            raise ValueError('ADC input has no held control to release')
        held = self._held
        if 'contacts' in held:
            for port, pin, active, _ in held['contacts']:
                self.board.native.xpp_gpio_input(self.GPIO_NODE, port, pin, not active)
            self._held = None
            return dict(held)
        if 'gpio' in held:
            self.board.native.xpp_gpio_input(self.GPIO_NODE, *held['gpio'], not held['active_level'])
            self._held = None
            return dict(held)
        if held.get('conditional') and self.conditional_active(
                held['control_id'], held['previous'], (held['scanner_index'],)):
            raise ValueError('Rest level does not release the held conditional control')
        self.board.native.xpp_adc_input(self.ADC_NODE, held['channel'], held['previous'])
        self.levels[held['channel']] = held['previous']
        self._held = None
        return dict(held)

    def set_position(self, control_id, position_id):
        """Move a positioned dial or latching lever to one declared position and leave it there."""
        if self._binding_kind(control_id) not in ('dial', 'lever'):
            raise ValueError('Set_position requires a positioned dial or lever')
        ring = self._ring_row(control_id, position_id)
        if ring is not None:
            return self._turn_ring(control_id, position_id, *ring)
        resolved = self.interval(control_id, position_id)
        channel = resolved['channel']
        if self._held is not None and self._held.get('channel') == channel:
            raise ValueError('ADC channel holds a button')
        low, high = resolved['bounds']
        previous = self.levels[channel]
        if any(self._inside(previous, band) for band in resolved['bands']):
            raise ValueError('Dial is already at this position: ' + str(position_id))
        sample = self._rest_sample(channel, low, high)
        carried = self._carried_rings(channel, sample)
        self.board.native.xpp_adc_input(self.ADC_NODE, channel, sample)
        self.levels[channel] = sample
        for ring_channel, ring_sample in carried:
            self.board.native.xpp_adc_input(self.ADC_NODE, ring_channel, ring_sample)
            self.levels[ring_channel] = ring_sample
        return dict(**resolved, sample=sample, previous=previous)

    # A ring read against the dial it surrounds.

    def _ladder(self, operand):
        """(channel, runtime bands) of one ladder of an `adc_index_difference` row."""
        channel = self.connections.get(operand.get('connection_id'))
        if channel is None or not 0 <= channel < self.ADC_CHANNELS:
            raise ValueError('Ring row names no single-channel body connection')
        base = self._configuration_base()
        return channel, [self._interval_bounds(band, base) for band in operand['bands']]

    def _ladder_index(self, bands, level):
        """The first band holding ``level``, as the callback selects it, or None."""
        return next((index for index, band in enumerate(bands) if self._inside(level, band)), None)

    def _ring_row(self, control_id, position_id):
        target_id, field, value = self._binding(control_id, position_id)
        matches = [row for row in self.rows
                   if isinstance(row, Mapping)
                   and row.get('target') == dict(kind='control', control_id=target_id)
                   and row.get(field) == value
                   and (row.get('electrical') or {}).get('kind') == 'adc_index_difference']
        if len(matches) != 1:
            return None
        electrical = matches[0]['electrical']
        minuend, subtrahend = (self._ladder(electrical[name]) for name in ('minuend', 'subtrahend'))
        if (electrical.get('expected_result') != 1 or len(minuend[1]) != len(subtrahend[1])
                or minuend[0] == subtrahend[0]):
            raise ValueError('Ring row does not compare two equal ladders')
        return matches[0], minuend, subtrahend

    def _turn_ring(self, control_id, position_id, row, minuend, subtrahend):
        (channel, bands), (dial_channel, dial_bands) = minuend, subtrahend
        dial = self._ladder_index(dial_bands, self.levels[dial_channel])
        if dial is None:
            raise ValueError('The dial inside the ring is between positions')
        index = (dial + row['electrical']['difference']) % len(bands)
        previous = self.levels[channel]
        if self._ladder_index(bands, previous) == index:
            raise ValueError('Dial is already at this position: ' + str(position_id))
        sample = self._band_sample(bands, index)
        self.board.native.xpp_adc_input(self.ADC_NODE, channel, sample)
        self.levels[channel] = sample
        return dict(control_id=control_id, position_id=position_id, debug_key=row['debug_key'], event=row['event'],
                    physical_key=row['scanner']['witness'].get('physical_key'), scanner_index=row['scanner']['index'],
                    channel=channel, bounds=bands[index], competitors=[], sample=sample, previous=previous)

    def _band_sample(self, bands, index):
        low, high = bands[index]
        sample = (low + high) // 2
        if not 0 <= low <= high <= self.ADC_MAX or self._ladder_index(bands, sample) != index:
            raise ValueError('Ring band is empty or covered by an earlier band')
        return sample

    def _carried_rings(self, channel, sample):
        """(ring channel, new level) for each ring a turn of the dial on ``channel`` carries along."""
        carried = {}
        for row in self.rows:
            electrical = row.get('electrical') if isinstance(row, Mapping) else None
            if (not isinstance(electrical, Mapping) or electrical.get('kind') != 'adc_index_difference'
                    or self.connections.get(electrical['subtrahend'].get('connection_id')) != channel):
                continue
            ring_channel, bands = self._ladder(electrical['minuend'])
            if ring_channel in carried:
                continue
            _, dial_bands = self._ladder(electrical['subtrahend'])
            ring = self._ladder_index(bands, self.levels[ring_channel])
            before, after = (self._ladder_index(dial_bands, level) for level in (self.levels[channel], sample))
            if None in (ring, before, after):
                raise ValueError('A ring or the dial inside it is between positions')
            carried[ring_channel] = self._band_sample(bands, (ring + after - before) % len(bands))
        return list(carried.items())

    def _rest_sample(self, channel, low, high):
        """The centre of the widest part of ``low..high`` that presses no button of the channel.

        The auto mode lever shares its resistor ladder with the Fn, AE-L, AF-L and rear dial push
        buttons, whose press bands lie inside the lever's own intervals.
        """
        free = [(low, high)]
        for band_low, band_high in self._press_bands(channel):
            free = [part for start, end in free
                    for part in ((start, min(end, band_low - 1)), (max(start, band_high + 1), end))
                    if part[0] <= part[1]]
        if not free:
            raise ValueError('Position has no level clear of the channel\'s button bands')
        start, end = max(free, key=lambda part: part[1] - part[0])
        return (start + end) // 2

    def _press_bands(self, channel):
        """Every press band of the conditional button rows on ``channel``."""
        base = self._configuration_base()
        bands = []
        for row in self.rows:
            electrical = row.get('electrical') if isinstance(row, Mapping) else None
            if (not isinstance(electrical, Mapping) or electrical.get('kind') != 'adc'
                    or self.connections.get(electrical.get('connection_id')) != channel):
                continue
            bands += [self._interval_bounds(interval, base)
                      for interval in electrical.get('intervals', ())
                      if (interval.get('when') or {}).get('kind') == 'rows_inactive']
        return bands

    def position(self, control_id):
        """The declared position whose band holds the dial's current level, or None."""
        kind = self._binding_kind(control_id)
        if kind not in ('dial', 'lever'):
            raise ValueError('Position requires a positioned dial or lever')
        behavior = self.controls[control_id]['behavior']
        found = []
        for position in behavior['positions'] if kind == 'lever' else behavior['motion']['positions']:
            if position.get('asserted') is not True:
                continue
            ring = self._ring_row(control_id, position['id'])
            if ring is not None:
                row, (channel, bands), (dial_channel, dial_bands) = ring
                index, dial = (self._ladder_index(bands, self.levels[channel]),
                               self._ladder_index(dial_bands, self.levels[dial_channel]))
                if None not in (index, dial) and (index - dial) % len(bands) == row['electrical']['difference']:
                    found.append(position['id'])
                continue
            resolved = self.interval(control_id, position['id'])
            if any(self._inside(self.levels[resolved['channel']], band) for band in resolved['bands']):
                found.append(position['id'])
        return found[0] if len(found) == 1 else None

    # Endless command dials.

    # The dial model's phases over one positive cycle: bit 1 is the connection's first contact.
    ENCODER_PHASES = (0, 1, 3, 2)

    def dial_row(self, control_id, steps):
        """The located GPIO decoder row a turn of ``steps`` reports, or None on a body without one."""
        control = self.controls.get(control_id)
        motion = ((control or {}).get('behavior') or {}).get('motion') or {}
        binding = motion.get('increase' if steps > 0 else 'decrease')
        if not isinstance(binding, Mapping) or binding.get('kind') != 'debug_key':
            return None
        matches = [row for row in self.rows if isinstance(row, Mapping)
                   and row.get('target') == dict(kind='control', control_id=control_id)
                   and row.get('debug_key') == binding.get('name')
                   and (row.get('electrical') or {}).get('kind') == 'gpio_quadrature']
        return matches[0] if len(matches) == 1 else None

    def _cycle_sign(self, row):
        """The direction of the dial model whose Gray cycle this row's decoder table reports."""
        electrical = row['electrical']
        phases, table = electrical['phase_map'], electrical['transitions']
        turned = zip(self.ENCODER_PHASES, (*self.ENCODER_PHASES[1:], self.ENCODER_PHASES[0]))
        forward = {table[phases[new] * 4 + phases[old]] for old, new in turned} - {0}
        if len(forward) != 1:
            raise ValueError('Dial decoder table does not report one event per cycle')
        return 1 if electrical['decoder_event'] in forward else -1

    def turn_dial(self, control_id, steps):
        """Queue firmware steps on one endless dial; a positive count is the increase direction.

        The row's decoder table gives the direction of the contacts: the X-Pro2's front and rear
        dials bind their increase keys to opposite cycles."""
        if not isinstance(control_id, str) or not control_id:
            raise ValueError('Dial rotation requires a named body control')
        if type(steps) is not int or steps == 0 or abs(steps) > self.ENCODER_CYCLES:
            raise ValueError('Dial rotation needs a nonzero step count within the native '
                             'cycle bound')
        control = self.controls.get(control_id)
        behavior = control.get('behavior') if isinstance(control, Mapping) else None
        motion = behavior.get('motion') if isinstance(behavior, Mapping) else None
        if (not isinstance(behavior, Mapping) or behavior.get('kind') != 'dial'
                or not isinstance(motion, Mapping) or motion.get('kind') != 'steps'):
            raise ValueError('Dial rotation requires a stepped dial: ' + control_id)
        connection_ids = [connection for connection in (control.get('connection_ids') or ())
                          if connection in self.encoders]
        if len(connection_ids) != 1:
            raise ValueError('Dial has no single declared encoder connection: ' + control_id)
        connection_id = connection_ids[0]
        pins = [dict(port=port, pin=pin) for port, pin in self.encoders[connection_id]]
        node = self._encoder_node(connection_id, pins)
        options = node['model']['options']
        row = self.dial_row(control_id, steps)
        self.board.native.encoder_cycles(node['name'], steps if row is None else abs(steps) * self._cycle_sign(row))
        return dict(control_id=control_id, connection_id=connection_id, node=node['name'],
                    steps=steps, pins=pins, phase_ticks=options['phase_ticks'],
                    rest_phase=options['rest_phase'], queued_at_tick=self.board.virtual_ticks)

    def _encoder_node(self, connection_id, pins):
        """The one native dial node whose pads are this connection's, from the running graph."""
        try:
            graph = json.loads(self.board.native.input_graph())
        except (TypeError, ValueError) as error:
            raise ValueError('Encoder input graph is unavailable') from error
        nodes = graph.get('devices', {}).get('nodes') if isinstance(graph, Mapping) else None
        if not isinstance(nodes, list):
            raise ValueError('Encoder input graph has no device nodes')
        matches = [node for node in nodes
                   if isinstance(node, Mapping) and node.get('name') == connection_id
                   and isinstance(node.get('model'), Mapping)
                   and node['model'].get('kind') == 'encoder'
                   and isinstance(node['model'].get('options'), Mapping)
                   and node['model']['options'].get('pins') == pins]
        if len(matches) != 1:
            raise ValueError('Encoder connection does not select one native dial node: '
                             + connection_id)
        options = matches[0]['model']['options']
        if (type(options.get('phase_ticks')) is not int or options['phase_ticks'] <= 0
                or type(options.get('rest_phase')) is not int
                or not 0 <= options['rest_phase'] <= 3):
            raise ValueError('Native dial schedule has no valid phase pace')
        return matches[0]

    # Conditional callback rows.

    def _conditional_row(self, control_id):
        """The selected kind-5 row and its channel, when it carries scanner conditions."""
        target_id, field, debug_key = self._binding(control_id, None)
        if field != 'debug_key':
            return None
        matches = [row for row in self.rows
                   if isinstance(row, Mapping)
                   and row.get('target') == dict(kind='control', control_id=target_id)
                   and row.get('debug_key') == debug_key]
        if len(matches) != 1:
            return None
        row = matches[0]
        witness = (row.get('scanner') or {}).get('witness') or {}
        electrical = row.get('electrical')
        if witness.get('input_kind') != 'kind_5' or not isinstance(electrical, Mapping):
            return None
        if (electrical.get('kind') != 'adc' or electrical.get('callback') is None
                or electrical.get('expected_result') != 1
                or not any('when' in interval for interval in electrical.get('intervals', ()))):
            return None
        channel = self.connections.get(electrical.get('connection_id'))
        if channel is None or not 0 <= channel < self.ADC_CHANNELS:
            raise ValueError('Conditional ADC row names no single-channel body connection')
        return row, channel

    def _interval_bounds(self, interval, base):
        if interval.get('kind') == 'literal':
            return interval['lower'], interval['upper']
        if interval.get('kind') != 'configuration_u16':
            raise ValueError('ADC interval kind is unsupported')
        low, high = (int.from_bytes(self._read(base + interval[key], 2), 'little')
                     for key in ('lower', 'upper'))
        return low, high

    def conditional_active(self, control_id, sample, held_rows):
        """Whether the row's proved callback reports pressed at ``sample`` with ``held_rows`` held."""
        found = self._conditional_row(control_id)
        if found is None:
            raise ValueError('Control has no conditional ADC row: ' + str(control_id))
        row, _ = found
        own = row['scanner']['index']
        held = set(held_rows)
        base = self._configuration_base()
        for interval in row['electrical']['intervals']:
            low, high = self._interval_bounds(interval, base)
            if not low <= sample <= high:
                continue
            when = interval.get('when')
            if when is not None:
                if when['kind'] == 'rows_inactive' and held & set(when['rows']):
                    continue
                if when['kind'] == 'self_active' and own not in held:
                    continue
            if any(self._inside(sample, self._interval_bounds(excluded, base))
                   for excluded in interval.get('unless', ())):
                continue
            return True
        return False

    def conditional_bands(self, control_id):
        """Runtime press bands of a conditional row (those guarded by sibling rows)."""
        found = self._conditional_row(control_id)
        if found is None:
            raise ValueError('Control has no conditional ADC row: ' + str(control_id))
        row, channel = found
        base = self._configuration_base()
        bands = [self._interval_bounds(interval, base) for interval in row['electrical']['intervals']
                 if (interval.get('when') or {}).get('kind') == 'rows_inactive']
        if not bands or any(not 0 <= low <= high <= self.ADC_MAX for low, high in bands):
            raise ValueError('Conditional ADC row has an empty or out-of-range press band')
        return row, channel, bands

    def _channel_rows(self, channel, exclude):
        """Kind-1 rows on ``channel`` with their runtime bounds."""
        base = self._configuration_base()
        rows = []
        for other in self.rows:
            witness = ((other.get('scanner') or {}).get('witness') or {}) if isinstance(other, Mapping) else {}
            if other is exclude or witness.get('source') != channel or witness.get('input_kind') != 'kind_1':
                continue
            rows.append((other, self._bounds(witness, base)))
        return rows

    def _press_conditional(self, control_id):
        row, channel, bands = self.conditional_bands(control_id)
        previous = self.levels[channel]
        others = self._channel_rows(channel, row)
        # The band whose centre leaves every other row of the channel as it was.
        choices = [(low + high) // 2 for low, high in bands
                   if all(self._inside(previous, bounds) == self._inside((low + high) // 2, bounds)
                          for _, bounds in others)]
        if len(choices) != 1:
            raise ValueError('Conditional press has no single band for the current channel state')
        sample = choices[0]
        if self.conditional_active(control_id, previous, ()):
            raise ValueError('ADC channel already presses the selected control')
        if not self.conditional_active(control_id, sample, ()):
            raise ValueError('Conditional press band does not press the selected control')
        self.board.native.xpp_adc_input(self.ADC_NODE, channel, sample)
        self.levels[channel] = sample
        self._held = dict(control_id=control_id, debug_key=row['debug_key'], event=row['event'],
                          physical_key=row['scanner']['witness'].get('physical_key'),
                          scanner_index=row['scanner']['index'], channel=channel,
                          bounds=(sample, sample), bands=bands, competitors=[],
                          sample=sample, previous=previous, conditional=True)
        return dict(self._held)

    def _binding_kind(self, control_id):
        if not isinstance(control_id, str) or not control_id:
            raise ValueError('Control ID must be nonempty text')
        control = self.controls.get(control_id)
        behavior = control.get('behavior') if isinstance(control, Mapping) else None
        if not isinstance(behavior, Mapping):
            raise ValueError('Control has no declared input behavior: ' + str(control_id))
        return behavior.get('kind')
