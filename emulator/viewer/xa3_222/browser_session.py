"""Paced X-A3 browser inputs and interactive session."""
from __future__ import annotations
from collections import deque

from emulator.viewer.scanout_session import WarmScanoutSession
from emulator.viewer.session_power import SessionPower
from .inputs import MenuInputs, MenuKey

BINDINGS = {
    'menu_ok': 'ok',
    'disp': 'back',
    'up': 'up',
    'down': 'down',
    'left': 'left',
    'right': 'right',
    'q': 'q',
    'play': 'play',
    'fn': 'fn',
    'command_push': 'ok',
}
HOLD_TICKS = 1_200_000


class Xa3BrowserSession(WarmScanoutSession):
    def __init__(self, board, output=None, *, options=None, frame_format='rgb'):
        from emulator.viewer_support import for_firmware
        super().__init__(board, output, viewer=for_firmware('xa3-222'),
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
        fresh = make_board(resolve('xa3-222'),
                           card_media=(card.medium(), card.state()['present'], card.state()['protected']),
                           execution_policy=self.board.execution_policy)
        self.board.retain_persistent_media(fresh)
        return fresh

    def _enqueue(self, key, pressed):
        if self.board.failure or self.execution_error or not self.power.on:
            raise ValueError('Restore or power on before another input')
        if len(self.pending) >= 64:
            raise ValueError('X-A3 input queue is full')
        self.pending.append((MenuKey.parse(key).value, pressed))

    def physical_input(self, action, options):
        identifier = options.get('id')
        if identifier == 'power' and action == 'set_position':
            if options.get('position') == 'off': return self.power_off()
            if options.get('position') == 'on': return self.power_on()
            raise ValueError('Power position must be on or off')
        if action in ('press', 'release') and set(options) == {'id'} and identifier in BINDINGS:
            self._enqueue(BINDINGS[identifier], action == 'press')
        elif action == 'rotate' and set(options) == {'id', 'steps'} and identifier in ('subcommand', 'main_command'):
            steps = options['steps']
            if type(steps) is not int or not 1 <= abs(steps) <= 16:
                raise ValueError('Rotation requires 1..16 signed steps')
            if len(self.pending) + 2 * abs(steps) > 64:
                raise ValueError('X-A3 input queue is full')
            for _ in range(abs(steps)):
                key = 'dial-right' if steps > 0 else 'dial-left'
                self._enqueue(key, True)
                self._enqueue(key, False)
        elif action == 'click' and identifier in BINDINGS:
            self._enqueue(BINDINGS[identifier], True)
            self._enqueue(BINDINGS[identifier], False)
        else:
            raise ValueError(f'Unsupported X-A3 browser input: {action} {options}')
        return {'pending_inputs': len(self.pending)}

    def press(self, key, **kwargs):
        k = MenuKey.parse(key).value
        self.inputs.press(k)
        self.inputs.release()
        return self.sample(pixels=True)

    def key(self, options):
        if set(options) != {'key'}:
            raise ValueError('A queued key requires exactly one key name')
        key = MenuKey.parse(options['key']).value
        self.inputs.press(key)
        self.inputs.release()
        return self.sample(pixels=True)

    def _pump(self):
        now = self.board.virtual_ticks
        if self.active is None:
            if not self.pending or now < self.release_tick or not self.inputs.availability()['ready']:
                return
            key, pressed = self.pending.popleft()
            if not pressed:
                return
            self.inputs.press(key)
            self.active = dict(key=key, phase=0, started=now, ready=now + HOLD_TICKS)
            self.completed += 1
        active = self.active
        if now < active['ready'] or not self.pending:
            return
        key, pressed = self.pending[0]
        if pressed or key != active['key']:
            return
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
        ready = self.inputs.availability()['ready'] and self.power.on and not self.board.failure and not self.execution_error
        state['navigation'] = dict(
            self.inputs.current_state(ready=ready),
            ready=ready,
            can_input=ready,
            supported=True,
            pending_inputs=len(self.pending),
            physical_input_queue=dict(pending=len(self.pending), active=self.active,
                                      completed=self.completed)
        )
        state['firmware'] = {
            'filename': 'FWUP0011.DAT',
            'model': 'X-A3',
            'version': '2.22',
            'modified': False,
            'can_replace': False,
        }
        state['display']['frame_count'] = getattr(self.board, 'frame_sequence', 0)
        state['power'] = self.power.state()
        if not self.power.on:
            self.raw = bytes(640 * 480 * 3) if pixels else b''
            state['display'].update(width=640, height=480, last_frame=None)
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
