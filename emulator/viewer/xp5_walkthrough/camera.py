"""The XP5 catalog board as a walkthrough camera, with the key scanner as input acceptance."""
from contextlib import contextmanager, nullcontext
from copy import deepcopy
from pathlib import Path

from emulator.viewer.camera import Camera

TICKS_PER_SECOND = 1_000_000_000
LIMITS = ('Strict XP5 catalog-session execution under the catalog\'s declared execution policy; screenshots '
          'are the LCD frames the display scanned out of what the firmware programmed, the newest one '
          'after a quiet interval. Emulator execution is not a physical-camera observation.')


class Xp5Camera(Camera):
    """A cold-booted XP5 catalog board. Subclasses bind a body by catalog facts only."""

    def __init__(self, inventory, output, *, catalog, card_files=None, board_profile=None,
                 settings_capture=None, shared_boot=True):
        if inventory.manifest.get('mods') or inventory.manifest.get('mode') != 'stock':
            raise ValueError('XP5 stock walkthroughs run the stock firmware only; no mod image is modeled')
        if board_profile not in (None, {'inputs': 'still-capture'}) or settings_capture is not None or card_files:
            raise ValueError('XP5 stock walkthroughs use the catalog run configuration and its declared boot only')
        self.catalog, self.inventory, self.output = catalog, inventory, Path(output)
        data = catalog.data
        self._inputs, self._execution = data['inputs'], data['execution']
        self._observation, self._boot = data['observation'], data['boot']
        self.symbols = catalog.stock_symbols()
        self.ticks_per_second = TICKS_PER_SECOND
        self.guide, self._closed, self.input_index = None, False, None
        self._frame, self._frame_tick = None, 0
        self._positions = dict(self._boot.get('run_defaults', {}))
        self._positions.update(self._boot.get('positions', {}))
        self.board = self._open_board()
        self._start_tick = self.board.virtual_ticks
        self._cold_boot()
        self._start_tick = self.board.virtual_ticks

    # Boot

    def _open_board(self):
        from tools import firmware_registry as registry
        from tools.emulator.prepare.xp5 import Xp5Board
        entry = self.catalog.entry
        profile = self.catalog.data['profile']
        board = Xp5Board(configuration_id=profile['configuration_id'], overlays=tuple(profile['overlays']),
                         engine=self._execution['engine'], quantum=self._execution['scheduling_quantum'],
                         update=registry.source_path(entry),
                         execution_policy=self._execution['execution_policy'])
        start = board.virtual_ticks
        hold = round(self._boot['setup_hold_seconds'] * TICKS_PER_SECOND)
        for at_ms, key in self._boot['setup_presses']:
            press = start + at_ms * 1_000_000
            board.input(key, True, at=press)
            board.input(key, False, at=press + hold)
        return board

    def _cold_boot(self):
        """Run to a drawn REC screen held for `rec_settle_seconds`, then to `ready_seconds`."""
        record = self.catalog.modes['record']
        self.wait_until(lambda: self.mode() == record and self._drawn(), 'a drawn REC screen',
                        seconds=self._boot['rec_wall_guest_seconds'])
        self._run_for(self._boot['rec_settle_seconds'])
        self.wait_until(lambda: self.board.virtual_ticks >= round(self._boot['ready_seconds'] * TICKS_PER_SECOND),
                        'the declared ready time', seconds=self._boot['ready_seconds'])
        self.fixtures = [
            dict(description='Cold boot of the registered update to a drawn REC screen',
                 configuration=self.catalog.data['profile']['configuration_id'],
                 engine=self._execution['engine'], execution_policy=self._execution['execution_policy'],
                 setup_presses=[list(row) for row in self._boot['setup_presses']],
                 limits=self._boot['basis'])]

    # Execution

    def _step_ticks(self):
        return round(self._execution['step_seconds'] * TICKS_PER_SECOND)

    def _run(self, ticks=None):
        board = self.board
        board.run(self._step_ticks() if ticks is None else ticks)
        if board.failure is not None:
            raise RuntimeError(f'Strict XP5 execution failed: {board.failure["message"]}')
        newest = None
        for frame in board.scanout_frames():
            if frame['output'] == self._observation['display_output']:
                newest = frame
        if newest is not None:
            self._frame, self._frame_tick = newest, board.virtual_ticks
            if self.guide is not None and not self._closed:
                self.guide.frame(self._frame_image(), self._seconds())

    def wait_until(self, predicate, description, *, seconds):
        """Run until `predicate()` is truthy; the bound is guest time, the only clock that means anything
        under the interactive policy."""
        deadline = self.board.virtual_ticks + round(seconds * TICKS_PER_SECOND)
        while True:
            value = predicate()
            if value:
                return value
            if self.board.virtual_ticks >= deadline:
                raise TimeoutError(f'XP5 walkthrough timed out waiting for {description}: {self.state()}')
            self._run()

    def _run_for(self, seconds):
        end = self.board.virtual_ticks + round(seconds * TICKS_PER_SECOND)
        while self.board.virtual_ticks < end:
            self._run()

    def _seconds(self):
        return (self.board.virtual_ticks - self._start_tick) / TICKS_PER_SECOND

    def check(self, state):
        if state.get('failure') or state.get('execution_error'):
            raise RuntimeError(str(state.get('failure') or state['execution_error']))
        return state

    # Observation

    def mode(self):
        """The UI mode word."""
        return int.from_bytes(bytes(self.board.read_memory(self._observation['ui_mode'], 4)), 'little')

    def render_probe(self):
        return dict(ui_mode=self.mode(), frame=None if self._frame is None else self._frame['sequence'])

    def state(self):
        return dict(virtual_ticks=self.board.virtual_ticks, ui_mode=self.mode(),
                    frame=None if self._frame is None else self._frame['sequence'])

    def _drawn(self):
        """A frame with picture content: not all one color."""
        frame = self._frame
        if frame is None:
            return False
        pixels = bytes(frame['rgba'])
        return len(set(pixels[::4099])) > 1

    def execution_provenance(self):
        mode = 'strict' if not self.board.discovery else 'discovery'
        return dict(execution_mode=mode, substitutions=[], continuations=[],
                    started_from=dict(kind='cold', execution_mode=mode, ancestry=[]),
                    engine=self._execution['engine'], execution_policy=self._execution['execution_policy'])

    # Recording

    def start_recording(self, guide):
        self.guide, self._closed = guide, False
        self._start_tick = self.board.virtual_ticks
        guide.report['fixtures'].extend(deepcopy(self.fixtures))
        guide.report['profile'] = dict(configuration_id=self.catalog.data['profile']['configuration_id'],
                                       overlays=self.catalog.data['profile']['overlays'])
        guide.report['limits'] = LIMITS

    def begin_segment(self):
        self._start_tick = self.board.virtual_ticks

    def stop_recording(self):
        self._closed = True

    def _frame_image(self):
        import numpy as np
        from fujimod.recording import Frame
        frame = self._frame
        rgba = np.frombuffer(bytes(frame['rgba']), np.uint8).reshape(frame['height'], frame['width'], 4)
        return Frame.rgb(frame['width'], frame['height'], rgba[..., :3].tobytes())

    def capture(self):
        """The newest LCD frame after a quiet interval (live view never goes quiet: a fixed delay then)."""
        since = self.board.virtual_ticks
        first = None if self._frame is None else self._frame['sequence']
        last = [first, since]
        quiet = round(self._observation['capture_quiet_seconds'] * TICKS_PER_SECOND)

        def settled():
            now = self.board.virtual_ticks
            if self._frame is not None and self._frame['sequence'] != last[0]:
                last[:] = self._frame['sequence'], now
            if self._frame is None:
                return False
            return now - last[1] >= quiet or now - since >= 2 * quiet
        self.wait_until(settled, 'an LCD frame', seconds=5)
        if self.guide is not None:
            self.guide.report.setdefault('captures', []).append(dict(
                output=self._observation['display_output'], sequence=self._frame['sequence'],
                width=self._frame['width'], height=self._frame['height'], frame_tick=self._frame_tick,
                virtual_ticks=self.board.virtual_ticks))
        return self._frame_image()

    # Physical input

    @contextmanager
    def _input(self):
        with self.guide.action() if self.guide is not None else nullcontext():
            yield

    @staticmethod
    def _presentation(control_id, steps=None):
        if steps:
            return control_id + ('.increase' if steps > 0 else '.decrease')
        return control_id

    def _physical_control_document(self):
        from tools.bringup.reference_inputs import _catalog_controls
        selected = _catalog_controls(self.catalog.entry, root=self.catalog.root)
        if selected is None:
            raise ValueError('Firmware has no catalog control documents')
        return selected['physical_controls']

    def stock_control_wiring(self):
        """Exercise bound ladder keys. The stock guide counts every other action as unsupported."""
        coverage = self._inputs.get('control_input')
        if coverage is None:
            return None
        bindings = self._inputs['bindings']
        rows = self._inputs['acceptance']['rows']
        rungs = {rung['control_id'] for ladder in self._physical_control_document()['ladders']
                 for rung in ladder['rungs']}
        if coverage['wiring'] != 'physical_ladders' or not bindings.keys() <= rungs:
            raise ValueError('Stock buttons must be on a physical ladder')
        if not set(bindings.values()) <= rows.keys():
            raise ValueError('Every bound button needs a scanner row')
        playback = coverage['playback']
        if bindings.get(playback) != 'PLAY':
            raise ValueError('Playback requires a PLAY binding')
        return list(bindings), playback

    def physical_controls(self):
        controls = self._physical_control_document()['controls']
        if not any(item.get('connection_ids') for item in controls.values()):
            raise ValueError('The body catalog declares no control connections, so no physical input can be addressed')
        return controls

    def control_positions(self, control_id):
        controls = self._physical_control_document()['controls']
        return [dict(id=item['id'], label=item.get('label') or item['id'])
                for item in (controls.get(control_id) or {}).get('positions') or ()]

    def control_position(self, control_id):
        return self._positions.get(control_id)

    def _key_name(self, control_id):
        base, _, direction = control_id.partition('.')
        if direction:
            return self._inputs['pads'][base][direction]
        return self._inputs['bindings'][control_id]

    def _stable(self, row):
        scanner = self._inputs['acceptance']['scanner']
        address = scanner['base'] + row * scanner['stride'] + scanner['stable_offset']
        return self.board.read_memory(address, 1)[0]

    def set_input(self, control_id, state, *, edge=None, position=None, steps=None, seconds=3):
        """Apply one key input and return once the stock scanner's debounced state for its row matches.

        A press returns when the row reads 1 and a release when it reads 0; both are the firmware's
        own key scanner, so the input is accepted by stock code before the call returns."""
        if state not in ('pressed', 'released'):
            raise NotImplementedError(f'{self.catalog.data["body_id"]}: input {state!r} has no located '
                                      'electrical input (walkthrough.json inputs.unsupported)')
        name = self._key_name(control_id)
        row = self._inputs['acceptance']['rows'][name]
        pressed = state == 'pressed'
        if edge is not None and self.guide is not None:
            index = self.guide.input(self._presentation(control_id), edge, self._seconds())
            if edge:
                self.input_index = index
        applied = self.board.virtual_ticks
        self.board.input(name, pressed, at=applied)
        self.wait_until(lambda: self._stable(row) == int(pressed),
                        f'the stock scanner to {"accept" if pressed else "release"} {name} (row {row})',
                        seconds=seconds)
        return applied

    def _key(self, name, *, hold_seconds=None, presentation=None):
        hold = self._inputs['key_hold_seconds'] if hold_seconds is None else hold_seconds
        row = self._inputs['acceptance']['rows'][name]
        label = presentation or name
        if self.guide is not None:
            self.input_index = self.guide.input(label, True, self._seconds())
        self.board.input(name, True)
        self.wait_until(lambda: self._stable(row) == 1, f'{name} accepted', seconds=hold + 3)
        self._run_for(hold)
        self.board.input(name, False)
        self.wait_until(lambda: self._stable(row) == 0, f'{name} released', seconds=3)
        if self.guide is not None:
            self.guide.input(label, False, self._seconds())

    def return_to_shooting(self, *, fresh_frame=False):
        """Leave a menu or playback with BACK until REC holds a drawn screen."""
        record = self.catalog.modes['record']
        for _ in range(4):
            if self.mode() == record:
                break
            self._key(self._inputs['return_key'])
            try:
                self.wait_until(lambda: self.mode() == record, 'the REC screen', seconds=3)
            except TimeoutError:
                continue
        prior = self.render_probe()['frame'] if fresh_frame else None
        self.wait_until(lambda: self.mode() == record and self._drawn()
                        and (not fresh_frame or self._frame['sequence'] != prior),
                        'a drawn REC screen', seconds=5)

    def unsupported(self, name):
        return self._inputs['unsupported'][name]

    def close(self):
        self.board.close()
