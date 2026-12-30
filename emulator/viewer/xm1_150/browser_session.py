"""Paced X-M1 browser inputs through the existing calibrated ADC/GPIO adapter.

The browser has LCD and menu controls. Host RGB scenes, shutter, and the main
command dial have no browser bindings for this firmware and are not exposed.
"""
from collections import deque

from emulator.viewer.scanout_session import WarmScanoutSession
from emulator.viewer.session_power import SessionPower
from .inputs import MenuInputs, MenuKey

BINDINGS = {'menu_ok': 'ok', 'disp': 'back', 'up': 'up', 'down': 'down',
            'left': 'left', 'right': 'right', 'q': 'q', 'play': 'play',
            'fn': 'fn', 'command_push': 'dial-push'}
# Declared 100ms minimum press and release windows at the 12MHz guest clock.
# Fast-forwarded idle ticks make an instruction-count conversion too short.
HOLD_TICKS = 1_200_000


class Xm1BrowserSession(WarmScanoutSession):
    def __init__(self, board, output=None, *, options=None, frame_format='rgb'):
        from emulator.viewer_support import for_firmware
        super().__init__(board, output, viewer=for_firmware('xm1-150'),
                         options=options, frame_format=frame_format)
        self.inputs = MenuInputs(board)
        self.pending = deque()
        self.active = None
        self.release_tick = 0
        self.completed = 0
        self.power = SessionPower(self._cold_board)

    def _cold_board(self):
        from tools.emulator.prepare.camera_run import resolve, make_board
        from tools.emulator.prepare.card import CardFiles
        card = CardFiles.for_board(self.board)
        fresh = make_board(resolve('xm1-150'),
                           card_media=(card.medium(), card.state()['present'], card.state()['protected']),
                           execution_policy=self.board.execution_policy)
        self.board.retain_persistent_media(fresh)
        return fresh

    def _enqueue(self, key, pressed):
        if self.board.failure or self.execution_error or not self.power.on:
            raise ValueError('Restore or power on before another input')
        if len(self.pending) >= 64:
            raise ValueError('X-M1 input queue is full')
        self.pending.append((MenuKey.parse(key).value, pressed))

    def physical_input(self, action, options):
        identifier = options.get('id')
        if identifier == 'power' and action == 'set_position' and set(options) == {'id', 'position'}:
            if options['position'] == 'off': return self.power_off()
            if options['position'] == 'on': return self.power_on()
            raise ValueError('Power position must be on or off')
        if action in ('press', 'release') and set(options) == {'id'} and identifier in BINDINGS:
            self._enqueue(BINDINGS[identifier], action == 'press')
        elif action == 'rotate' and set(options) == {'id', 'steps'} and identifier == 'subcommand':
            steps = options['steps']
            if type(steps) is not int or not 1 <= abs(steps) <= 16:
                raise ValueError('Sub-command rotation requires 1..16 signed steps')
            if len(self.pending) + 2 * abs(steps) > 64:
                raise ValueError('X-M1 input queue is full')
            for _ in range(abs(steps)):
                key = 'dial-right' if steps > 0 else 'dial-left'
                self._enqueue(key, True)
                self._enqueue(key, False)
        else:
            raise ValueError('Unsupported X-M1 browser input')
        return {'pending_inputs': len(self.pending)}

    def key(self, options):
        if set(options) != {'key'}:
            raise ValueError('A queued key requires exactly one key name')
        key = MenuKey.parse(options['key']).value
        if len(self.pending) > 62:
            raise ValueError('X-M1 input queue is full')
        self._enqueue(key, True)
        self._enqueue(key, False)
        return self.sample(pixels=False)

    def _pump(self):
        now = self.board.virtual_ticks
        if self.active is None:
            if not self.pending or now < self.release_tick or not self.inputs.availability()['ready']:
                return
            key, pressed = self.pending.popleft()
            if not pressed:
                raise ValueError('X-M1 release without a corresponding press')
            self.inputs.press(key)
            self.active = dict(key=key, phase=0, started=now, ready=now + HOLD_TICKS)
            self.completed += 1
        active = self.active
        if self.inputs.phase_count > 1:
            if not self.inputs.phase_acknowledged():
                if now - active['started'] > 3_000_000:
                    raise RuntimeError('X-M1 dial scanner did not acknowledge its GPIO phase')
                return
            if active['phase'] + 1 < self.inputs.phase_count:
                active['phase'] += 1
                self.inputs.phase(active['phase'])
                active['started'] = now
                return
        if now < active['ready'] or not self.pending:
            return
        key, pressed = self.pending[0]
        if pressed or key != active['key']:
            raise ValueError('Release the active X-M1 control before another press')
        self.pending.popleft()
        self.inputs.release()
        self.active = None
        self.release_tick = now + HOLD_TICKS
        self.completed += 1

    def _advance(self, limit, *, pause_at_tick=None):
        if not self.power.on: return
        self._pump()
        super()._advance(limit, pause_at_tick=pause_at_tick)
        if self.board.failure is None and self.execution_error is None:
            self._pump()

    def sample(self, pixels=True, *, diagnostics=False):
        state = super().sample(pixels=pixels and self.power.on, diagnostics=diagnostics)
        ready = self.inputs.availability()['ready']
        state['navigation'] = dict(self.inputs.current_state(ready=ready),
            ready=ready, supported=True, pending_inputs=len(self.pending),
            physical_input_queue=dict(pending=len(self.pending), active=self.active,
                                      completed=self.completed))
        state['power'] = self.power.state()
        if not self.power.on:
            self.raw = bytes(720 * 480 * 3) if pixels else b''
            state['display'].update(width=720, height=480, last_frame=None)
        return state

    def power_off(self):
        self.power.power_off()
        return self.sample()

    def power_on(self):
        power = self.power
        board = self.power.power_on()
        if board is not None:
            self.__init__(board, options=board._factory_options, frame_format=self.frame_format)
            self.power = power
        return self.sample()
