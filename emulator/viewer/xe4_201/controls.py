"""Physical controls for the X-E4 2.01 stock control-input walkthrough.

The check drives every catalog control that has a connection: the buttons, the four
focus-stick directions, the press of the front command dial, and each position of the
exposure compensation and shutter speed dials. A button is an ADC key or a GPIO contact;
a dial position is one band of the dial's ADC channel. A press stays down until the firmware's own scanner stable byte shows it, then the
release stays up until that byte clears. The same rule is why a one-step Q hold
opens the focus-area screen instead of the Q menu.

Nothing writes guest memory. A turn of the front command dial is refused, and is not
among the checks: its encoder is declared, not located. The released ADC sample is the one `_adc_key` already
drives, not a new measurement.
"""
from contextlib import contextmanager, nullcontext

# Instructions allowed for the scanner to show one edge. `_adc_key` and `_gpio_key` use the same bound.
ACCEPT_LIMIT = 500_000_000
# Released ADC code `_adc_key` writes after the scanner has seen the press.
RELEASED_ADC = 4095


class ControlIds:
    """Scanner rows and the stable byte the firmware debounces, from the resolved catalog control
    IDs (the generated rows joined with their links)."""

    def __init__(self, firmware_id):
        from fujimod.emulator.catalog import resolve_reference
        from tools import catalog_records
        _, firmware = catalog_records.firmware_records()[firmware_id]
        self.document = resolve_reference(firmware['body_id'], firmware_id)['control_ids']
        reader = self.document['input_readers']['scanner']
        scanner = self.document['scanner']
        self.base, self.stride = scanner['base'], scanner['stride']
        self.stable_offset = reader['stable_offset']
        self.pressed, self.released = reader['pressed_value'], reader['released_value']
        self.rows = self.document['inputs']

    def row_for(self, control_id):
        found = [row for row in self.rows
                 if (row.get('target') or {}).get('kind') == 'control'
                 and row['target']['control_id'] == control_id
                 and (row.get('electrical') or {}).get('kind') in ('adc', 'gpio')
                 and ((row.get('scanner') or {}).get('witness') or {}).get('input_kind') in ('kind_1', 'kind_2')]
        if len(found) != 1:
            raise ValueError(f'Expected one scanner row for {control_id}, found {len(found)}')
        return found[0]

    def stable_address(self, row):
        return self.base + row['scanner']['index'] * self.stride + self.stable_offset


class Controls:
    """Mixin of `XE4Camera`: the control-input guide contract."""

    input_index = None

    def _ids(self):
        if getattr(self, '_control_ids', None) is None:
            self._control_ids = ControlIds(self.catalog.firmware_id)
        return self._control_ids

    @contextmanager
    def _input(self):
        with self.guide.action() if self.guide is not None else nullcontext():
            yield

    @staticmethod
    def _presentation(control_id, steps=None):
        if steps:
            return control_id + ('.increase' if steps > 0 else '.decrease')
        return control_id

    def _controls_document(self):
        from tools.bringup.reference_inputs import _catalog_controls
        selected = _catalog_controls(self.catalog.entry, root=self.catalog.root)
        if selected is None:
            raise ValueError('Firmware has no catalog control documents')
        return selected['physical_controls']['controls']

    def physical_controls(self):
        """The body catalog's physical controls. A command dial's turns are left out, as an unconnected
        control is: its connection is its press, and the encoder is declared but not located."""
        controls = self._controls_document()
        if not any(item.get('connection_ids') for item in controls.values()):
            raise ValueError('X-E4: no catalog control connections')
        return {name: dict(item, behavior={key: value for key, value in item['behavior'].items() if key != 'motion'})
                if ((item.get('behavior') or {}).get('motion') or {}).get('kind') == 'steps' else item
                for name, item in controls.items()}

    def _position_rows(self, control_id):
        """{position: its scanner row} of a positioned control, by the row or debug key the catalog names."""
        motion = (self._controls_document()[control_id].get('behavior') or {}).get('motion') or {}
        if motion.get('kind') != 'positions':
            raise ValueError(f'{control_id} has no positions')
        rows, found = self._ids().rows, {}
        for item in motion['positions']:
            key = item['key']
            matches = [row for row in rows if (row['id'] == key['row'] if key['kind'] == 'scanner_row' else
                                               row.get('debug_key') == key['name']
                                               and (row.get('electrical') or {}).get('kind') == 'adc')]
            if len(matches) != 1:
                raise ValueError(f"Expected one scanner row for {control_id} {item['id']}, found {len(matches)}")
            found[item['id']] = matches[0]
        return found

    def _position_row(self, control_id, position):
        rows = self._position_rows(control_id)
        if position not in rows:
            raise ValueError(f'{control_id} has no position {position}')
        return rows[position]

    def control_position(self, control_id):
        """The position the firmware's scanner shows."""
        shown = [position for position, row in self._position_rows(control_id).items()
                 if self._scanner(row) == self._ids().pressed]
        if len(shown) != 1:
            raise ValueError(f'The scanner shows {len(shown)} positions of {control_id}: {shown}')
        return shown[0]

    def _turn_to(self, control_id, position):
        """Hold the dial's ADC channel at the midpoint of a position's runtime interval until the
        scanner's stable byte shows it; the channel stays there, as the dial does."""
        row = self._position_row(control_id, position)
        channel, sample = self._pressed_sample(row['scanner']['witness'])
        self.board.set_adc_input(channel, sample)
        self._wait_scanner(row, self._ids().pressed, f'{control_id} {position}')
        self._settle(self._execution['page_quiet_instructions'])

    def render_probe(self):
        return dict(ui_mode=self.mode(), frame=self.frame_sequence())

    def _pressed_sample(self, witness):
        """(channel, midpoint) of one ADC key's runtime calibration interval.

        The interval is the pair `_adc_key` reads from the configuration block. A missing
        or unordered pair is a refusal, not a guessed code.
        """
        location = self.catalog.configuration_location
        base = location['address']
        if location['kind'] == 'pointer':
            base = self.u32(base)
        low, high = (int.from_bytes(self.read(base + witness[key], 2), 'little')
                     for key in ('lower', 'upper'))
        if not 0 <= low < high <= 4095:
            raise ValueError(f'{witness.get("source")} has no valid runtime ADC interval')
        return witness['source'], (low + high) // 2

    def _scanner(self, row):
        return self.read(self._ids().stable_address(row), 1)[0]

    def _wait_scanner(self, row, value, description):
        self.wait_until(lambda: self._scanner(row) == value, description, instruction_limit=ACCEPT_LIMIT)

    def _drive(self, row, asserted):
        kind = row['electrical']['kind']
        if kind == 'adc':
            channel, sample = self._pressed_sample(row['scanner']['witness'])
            self.board.set_adc_input(channel, sample if asserted else RELEASED_ADC)
            return
        if kind != 'gpio':
            raise ValueError(f"{row['id']} is not an ADC or GPIO contact")
        port, pin = divmod(row['scanner']['witness']['source'], 1 << 16)
        active = bool(row['electrical']['expected_level'])
        self.board.set_gpio_input(port, pin, active if asserted else not active)

    def _note_input(self, control_id, edge):
        if edge is not None and self.guide is not None and not self._closed:
            index = self.guide.input(self._presentation(control_id), edge, self._seconds())
            if edge:
                self.input_index = index

    def set_input(self, control_id, state, *, edge=None, position=None, steps=None, seconds=3):
        """Hold or release one located contact until the scanner stable byte shows that edge, or turn a
        dial to one of its positions."""
        if state == 'position' and steps is None:
            self._note_input(control_id, edge)
            self._turn_to(control_id, position)
            return self.board.virtual_ticks
        if state not in ('pressed', 'released') or position is not None or steps is not None:
            raise ValueError('X-E4 control-input drives located contacts and dial positions only')
        del seconds
        row = self._ids().row_for(control_id)
        ids = self._ids()
        self._note_input(control_id, edge)
        if state == 'pressed':
            self._shown_before = (self.ui_word(), self.menu_open(), self.u32(self._observation['menu_node']))
            self._drive(row, False)
            self._wait_scanner(row, ids.released, f'{control_id} released')
            self._drive(row, True)
            self._wait_scanner(row, ids.pressed, f'{control_id} pressed')
        else:
            self._drive(row, False)
            self._wait_scanner(row, ids.released, f'{control_id} released')
            shown = (self.ui_word(), self.menu_open(), self.u32(self._observation['menu_node']))
            quiet = 'page_quiet_instructions' if shown != getattr(self, '_shown_before', shown) else 'quiet_instructions'
            self._settle(self._execution[quiet])
        return self.board.virtual_ticks

    def return_to_shooting(self, *, fresh_frame=False):
        """Leave playback with PLAY and a menu with BACK until REC holds a drawn screen."""
        record = self.catalog.modes['record']
        for _ in range(4):
            if self.mode() == record:
                break
            self.press('playback' if self.mode() == self.catalog.modes['play'] else 'back', until=False)
            try:
                self.wait_until(lambda: self.mode() == record, 'the REC screen', seconds=3)
            except TimeoutError:
                continue
        prior = self.frame_sequence() if fresh_frame else None
        self.wait_until(lambda: self.mode() == record and self._drawn()
                        and (not fresh_frame or self.frame_sequence() != prior),
                        'a drawn REC screen', seconds=5)
