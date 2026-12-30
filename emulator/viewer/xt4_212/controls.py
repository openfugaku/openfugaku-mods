"""Physical controls for the X-T4 2.12 stock walkthroughs: GPIO contacts in, the firmware's own acceptance out.

Every input is a GPIO contact or a command-dial detent the catalog's control IDs name
(`fujimod/catalog/firmware/xt4/2.12/control-ids.generated.json`). Nothing counts as accepted until the firmware shows it:

* A button, a focus-stick direction or a switch position is accepted when its scanner row's debounced byte in RAM
  (`scanner.base + index * stride + input_readers.scanner.stable_offset`) holds the pressed value; a release when it holds
  the released value. The scanner is the firmware's own, only read here.
* A command-dial detent is accepted when the firmware calls its dial counter helper (`observation.dial_event.entry`)
  with a physical key the catalog's event translation maps to the dial's increase or decrease event.
* The lens aperture ring is the fitted lens's, moved over the lens link (`set_lens_aperture_ring`). A position is
  accepted when the firmware's ring key for it is the one set (`aperture_ring.json`). For a stop the body's own lens
  lacks, the camera restarts with a declared lens that has it, and with its own lens again for the next stop that has.

Nothing writes guest memory.
"""
from contextlib import contextmanager, nullcontext
import json
from pathlib import Path

from emulator.boards.boot_profile import resolve_boot

# The STILL/MOVIE dial is one contact (GPIO 9.6, scanner row DRV-MOV): low is MOVIE, high STILL. The row's debug key
# names the movie drive position, the firmware's scanner byte reads 1 when the pin is low, and the REC screen then
# redraws as the movie screen (H.264 / MOV, 4K).
MODE_DIAL = {'MOVIE': 'DRV-MOV'}
APERTURE_RING = Path(__file__).with_name('aperture_ring.json')
# Instructions allowed for the firmware to show one input (about 0.5 guest s).
ACCEPT_LIMIT = 500_000_000
# A page change must hold still this long before the next key.
PAGE_STILL = 1_000_000_000
# Dial detents are spaced like the snapshot tests'.
TURN_SETTLE = 60_000_000


class ControlIds:
    """The catalog's control IDs for the scanner rows, their GPIO contacts and the event translation."""

    def __init__(self, firmware_id):
        from tools import catalog_records
        directory, firmware = catalog_records.firmware_records()[firmware_id]
        self.document = json.loads((directory / 'control-ids.generated.json').read_text())
        self.connections = {c['id']: c for c in catalog_records.body(firmware['body_id']).get('connections', [])}
        reader = self.document['input_readers']['scanner']
        scanner = self.document['scanner']
        self.base, self.stride = scanner['base'], scanner['stride']
        self.stable_offset, self.pressed, self.released = (
            reader['stable_offset'], reader['pressed_value'], reader['released_value'])
        self.rows = self.document['inputs']

    def row_for(self, control_id, debug_key=None):
        found = [row for row in self.rows if (row.get('target') or {}).get('kind') == 'control'
                 and row['target']['control_id'] == control_id and row.get('electrical')
                 and (debug_key is None or row.get('debug_key') == debug_key)]
        if len(found) != 1:
            raise ValueError(f'Expected one scanner row for {control_id} {debug_key or ""}, found {len(found)}')
        return found[0]

    def row_by_key(self, debug_key):
        found = [row for row in self.rows if row.get('debug_key') == debug_key and row.get('electrical')]
        if len(found) != 1:
            raise ValueError(f'Expected one scanner row for key {debug_key}, found {len(found)}')
        return found[0]

    def stable_address(self, row):
        return self.base + row['scanner']['index'] * self.stride + self.stable_offset

    def contacts(self, row):
        """[(port, pin, level)] a row's contacts hold while the row is asserted."""
        electrical = row['electrical']
        signals = self.connections[electrical['connection_id']]['signals']
        if electrical['kind'] == 'gpio':
            levels = [electrical['expected_level']]
        elif electrical['kind'] == 'gpio_contacts':
            levels = electrical['expected_levels']
        else:
            raise ValueError(f"Row {row['id']} has no GPIO contacts")
        if len(signals) != len(levels) or any(signal['kind'] != 'gpio' for signal in signals):
            raise ValueError(f"Row {row['id']} contacts do not match their connection")
        return [(signal['port'], signal['pin'], bool(level)) for signal, level in zip(signals, levels)]

    def dial_keys(self, event):
        """The physical keys the event translation maps to `event`."""
        return {row['physical_key'] for row in self.document['event_translation']['rows'] if row['event'] == event}

    def event_of(self, debug_key):
        events = {row['event'] for row in self.rows if row.get('debug_key') == debug_key}
        if len(events) != 1:
            raise ValueError(f'Expected one event for key {debug_key}, found {len(events)}')
        return events.pop()


class Controls:
    """Mixin of `XT4Camera`: the control-input guide contract."""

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
        """The body catalog's physical controls."""
        controls = self._controls_document()
        if not any(item.get('connection_ids') for item in controls.values()):
            raise ValueError('X-T4: no catalog control connections')
        return controls

    def render_probe(self):
        return dict(ui_mode=self.mode(), frame=self.frame_sequence())

    # Scanner observation

    def _scanner(self, row):
        return self.read(self._ids().stable_address(row), 1)[0]

    def _wait_scanner(self, row, value, description, seconds=3):
        self.wait_until(lambda: self._scanner(row) == value, description, instruction_limit=ACCEPT_LIMIT)

    def _hold_input(self, name, hold):
        """A guide's key press (`press`): held until the firmware's scanner reads its row pressed. Once the camera
        has settled after boot the scanner no longer sees a press as short as one execution step, and the key is
        lost (emulator, 2026-12-15: Focal page keys stopped about 4.5 guest s after start)."""
        ids = self._ids()
        self._wait_scanner(ids.row_by_key(name), ids.pressed, f'{name} pressed')

    def _released_input(self, name):
        """Then released until the scanner reads the row released, so the next press is an edge it debounces."""
        ids = self._ids()
        self._wait_scanner(ids.row_by_key(name), ids.released, f'{name} released')

    def _drive(self, contacts):
        for port, pin, level in contacts:
            self.board.set_gpio_input(port, pin, level)

    def _released_contacts(self, row):
        """The contacts' released levels: a single pad's opposite of its asserted level (FUNCTION and the rear dial
        push read asserted at the board's declared idle, so a press first drives them released); a contact group's
        declared running-camera levels."""
        asserted = self._ids().contacts(row)
        if row['electrical']['kind'] == 'gpio':
            return [(port, pin, not level) for port, pin, level in asserted]
        levels = self.catalog.profile.board['gpio_input']['levels']
        return [(port, pin, bool((levels[port] >> pin) & 1)) for port, pin, _ in asserted]

    def _row(self, control_id):
        return self._ids().row_for(control_id)

    def control_positions(self, control_id):
        """The positions the body catalog declares for a switch or dial, in catalog order (the list the stock
        focus and control-input features plan from; the X-T5 walkthrough reads the same declaration)."""
        return [dict(id=item['id'], label=item.get('label') or item['id'])
                for item in self._controls_document()[control_id].get('positions') or ()]

    def _aperture_ring(self):
        """The ring declaration, each catalog stop's F-number x 10 (A is 0), the stops the fitted lens has, in
        catalog order, and that lens."""
        located = json.loads(APERTURE_RING.read_text())
        motion = self._controls_document()[located['control']]['behavior']['motion']
        values = {item['id']: item['key']['value'] for item in motion['positions']}
        lens = getattr(self, '_fitted_lens', None) or self._body_lens()
        return located, values, self._ring_stops(lens, values), lens

    def _body_lens(self):
        from tools import catalog_records
        return catalog_records.body(self.catalog.data['body_id'])['hardware']['xp4_lens_mount']['lens_part_id']

    @staticmethod
    def _ring_stops(lens, values):
        """The catalog stops on this lens part's aperture ring."""
        from tools import catalog_records
        optics = catalog_records.part(lens)['model']['interface']['optics']
        widest, smallest = round(optics['widest_f'][0] * 10), round(optics['smallest_f'] * 10)
        return [stop for stop, value in values.items()
                if optics.get('aperture_ring') and value and widest <= value <= smallest]

    def _ring_lens(self, position):
        """The lens a ring position needs: the fitted one for A, else the body's own where its ring has the stop, else
        the first declared one that does. None when no lens has it."""
        located, values, _, fitted = self._aperture_ring()
        if values[position] == 0:
            return fitted
        return next((lens for lens in (self._body_lens(), *located['lenses'])
                     if position in self._ring_stops(lens, values)), None)

    def _fit_lens(self, lens):
        """Restart the camera with this lens part on the mount, unless it is fitted already. The emulated mount takes
        no lens while the camera runs, so the change is made with the camera off."""
        if lens == self._aperture_ring()[3]:
            return
        from dataclasses import replace
        from emulator.boards.profile import freeze, thaw
        from tools import catalog_records
        from tools.emulator.prepare.reference_profiles import xp4_lens_link_for_firmware
        profile = self.catalog.profile
        if lens != self._body_lens():
            board = thaw(profile.board)
            board['xp4_lens_link'] = xp4_lens_link_for_firmware(self.catalog.firmware_id, lens_part_id=lens)
            profile = replace(profile, board=freeze(board))
        name = catalog_records.part(lens)['model']['interface']['name']
        if self.guide is not None:
            self.guide.input(f'Fit {name}', True, self._seconds())
        evidence = self._restart(profile)
        self._fitted_lens = lens
        # A stock run holds the focus selector at S (`XT4Camera.__init__`).
        self._move('focus_mode_selector', 'S')
        fixture = dict(description=f'Restarted with the {name} fitted', lens=lens, evidence=evidence,
                       limits='A cold boot of the same start with another catalog lens on the mount, for aperture ring '
                              'stops; the lens was not changed while the camera ran.')
        self.fixtures.append(fixture)
        if self.guide is not None:
            self.guide.report.setdefault('fixtures', []).append(fixture)
            self.guide.input(f'Fit {name}', False, self._seconds())

    def unsupported_positions(self, control_id):
        """{position: reason} for the positions no input reaches: aperture ring stops no declared lens has."""
        located, values, _, _ = self._aperture_ring()
        if control_id != located['control']:
            return {}
        lenses = ', '.join((self._body_lens(), *located['lenses']))
        return {stop: f'No declared lens ({lenses}) has the F{value / 10:g} ring stop' for stop, value in values.items()
                if self._ring_lens(stop) is None}

    def control_position(self, control_id):
        """The position the firmware shows now: the selector row that reads pressed, the mode dial's, or the
        aperture ring stop in the UI's ring byte."""
        ids = self._ids()
        located = json.loads(APERTURE_RING.read_text())
        if control_id == located['control']:
            located, _, stops, _ = self._aperture_ring()
            keys = int.from_bytes(self.read(located['address'], located['width']), 'little') >> located['auto_bit']
            held = [n for n in range(len(stops) + 1) if keys >> n & 1]
            if len(held) != 1:
                return None
            return 'A' if held[0] == 0 else stops[held[0] - 1]
        if control_id == 'still_movie_mode_dial':
            return 'MOVIE' if self._scanner(ids.row_by_key(MODE_DIAL['MOVIE'])) == ids.pressed else 'STILL'
        for item in self._controls_document()[control_id]['behavior']['positions']:
            if self._scanner(ids.row_by_key(item['key']['name'])) == ids.pressed:
                return item['id']
        return None

    def _position_row(self, control_id, position):
        ids = self._ids()
        if control_id == 'still_movie_mode_dial':
            return ids.row_by_key(MODE_DIAL['MOVIE']) if position == 'MOVIE' else None
        for item in self._controls_document()[control_id]['behavior']['positions']:
            if item['id'] == position:
                return ids.row_by_key(item['key']['name'])
        raise ValueError(f'No X-T4 position {position} for {control_id}')

    # Input

    def set_input(self, control_id, state, *, edge=None, position=None, steps=None, seconds=3):
        """Apply one input and return once the firmware has shown it (see the module text)."""
        if state not in ('pressed', 'released', 'position', 'turn'):
            raise ValueError('Unsupported input state: ' + str(state))
        if (state == 'position') != (position is not None) or (state == 'turn') != (steps is not None):
            raise ValueError('Only a position input takes a position and only a turn takes steps')
        ids = self._ids()
        if state == 'turn':
            self._note_input(control_id, edge, steps)
            return self._turn(control_id, steps)
        if state == 'position':
            self._note_input(control_id, edge, None)
            return self._position(control_id, position)
        row = self._row(control_id)
        self._note_input(control_id, edge, None)
        if state == 'pressed':
            self._shown_before = (self.ui_word(), self.menu_open(), self.u32(self._observation['menu_node']))
            # Start from the released state the firmware has shown, so the press is an edge it must debounce.
            self._drive(self._released_contacts(row))
            self._wait_scanner(row, ids.released, f'{control_id} released')
            self._drive(ids.contacts(row))
            self._wait_scanner(row, ids.pressed, f'{control_id} pressed')
        else:
            self._drive(self._released_contacts(row))
            self._wait_scanner(row, ids.released, f'{control_id} released')
            # Stock drops or loses a key that arrives while the screen still redraws what the last one did.
            shown = (self.ui_word(), self.menu_open(), self.u32(self._observation['menu_node']))
            if shown != getattr(self, '_shown_before', shown):
                # The press opened or closed a page: PLAY pressed 0.15 guest s after MENU opened was left pending.
                self.wait_stock_still(quiet=PAGE_STILL, limit=6 * PAGE_STILL)
            else:
                self._settle(self._execution['quiet_instructions'])
        return self.board.virtual_ticks

    def _note_input(self, control_id, edge, steps):
        if edge is not None and self.guide is not None and not self._closed:
            index = self.guide.input(self._presentation(control_id, steps), edge, self._seconds())
            if edge:
                self.input_index = index

    def _position(self, control_id, position):
        """Move a switch to `position`. A switch already there is first moved to another position, so the firmware
        debounces a real move to the position and not a level it already held."""
        located, _, stops, _ = self._aperture_ring()
        ring = control_id == located['control']
        if ring and (lens := self._ring_lens(position)) is not None:
            self._fit_lens(lens)
            stops = self._aperture_ring()[2]
        if self.control_position(control_id) == position:
            others = [item['id'] for item in self._controls_document()[control_id]['positions']
                      if item['id'] != position and (not ring or item['id'] in stops)]
            self._move(control_id, others[0])
        return self._move(control_id, position)

    def _move(self, control_id, position):
        ids = self._ids()
        before = self._frame
        if control_id == json.loads(APERTURE_RING.read_text())['control']:
            located, values, stops, lens = self._aperture_ring()
            if position != 'A' and position not in stops:
                raise ValueError(f'The fitted lens ({lens}) has no aperture ring stop {position}')
            self.board.set_lens_aperture_ring(values[position])
            self.wait_until(lambda: self.control_position(control_id) == position,
                            f'the aperture ring at {position}', instruction_limit=ACCEPT_LIMIT)
        elif control_id == 'still_movie_mode_dial':
            movie = ids.row_by_key(MODE_DIAL['MOVIE'])
            contacts = ids.contacts(movie) if position == 'MOVIE' else self._released_contacts(movie)
            self._drive(contacts)
            self._wait_scanner(movie, ids.pressed if position == 'MOVIE' else ids.released,
                               f'the mode dial at {position}')
            # The REC screen redraws for the mode.
            self.wait_until(lambda: self._frame is not None and self._frame is not before
                            and self._frame['sequence'] != before['sequence'],
                            f'the {position} screen', instruction_limit=ACCEPT_LIMIT)
        else:
            row = self._position_row(control_id, position)
            self._drive(ids.contacts(row))
            self._wait_scanner(row, ids.pressed, f'{control_id} at {position}')
        return self.board.virtual_ticks

    def _turn(self, control_id, steps):
        """One detent of a command dial, accepted by the firmware's call of its dial counter helper."""
        if steps not in (1, -1):
            raise ValueError('An X-T4 command-dial turn is one detent')
        behavior = self._controls_document()[control_id]['behavior']['motion']
        key = behavior['increase' if steps > 0 else 'decrease']['name']
        wanted = self._ids().dial_keys(self._ids().event_of(key))
        entry = self._observation['dial_event']['entry']
        board, seen = self.board, []
        # A FujiMod card keeps the camera's mod-commit observer armed (walkthrough.py): the dial's point is added
        # beside it and every other point is handed to it; any other observer is refused.
        commits = getattr(self, 'mod_commits', None)
        kept = board.instruction_observer
        if kept is not None and (commits is None or kept != self._instruction):
            raise RuntimeError('Another instruction observer is armed on the board')
        others = [commits.entry] if kept is not None else []

        def observe(cpu, core, pc):
            from fujimod.emulator import registers
            if pc == entry:
                seen.append((cpu.reg_read(registers.R0), cpu.reg_read(registers.R1)))
            elif pc in others:
                kept(cpu, core, pc)
            else:
                raise RuntimeError(f'Unexpected X-T4 instruction point {pc:#x}')
        board.instruction_observer = observe
        cores = range(len(board.cpus))
        for core in cores:
            board.instruction_points(core, [entry, *others])
        try:
            board.turn_dial(control_id, steps)
            self.wait_until(lambda: any(call[1] in wanted for call in seen),
                            f'the firmware to decode {key} on {control_id}', instruction_limit=ACCEPT_LIMIT)
        finally:
            for core in cores:
                board.instruction_points(core, others)
            board.instruction_observer = kept
        self._run_for(TURN_SETTLE)
        return board.virtual_ticks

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
