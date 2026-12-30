"""Existing menu viewer with cooperative Testbed input for paced browser runs."""
from copy import deepcopy

from .session import X70MenuSession
from .inputs import ALIASES, KEY_RECORDS, GPIO_KEY_RECORDS


class X70TestbedSession(X70MenuSession):
    def __init__(self, board, output=None, *, options=None, frame_format='rgb'):
        super().__init__(board, output, options=options, frame_format=frame_format)
        from emulator.browser_factory import make_board
        from emulator.viewer.session_power import SessionPower
        cold_options = deepcopy(board._factory_options)
        def cold_board():
            from tools.emulator.prepare.card import retain_card_media
            options = deepcopy(cold_options)
            fresh = make_board(**options)
            fresh.set_execution_policy(self.board.execution_policy)
            retain_card_media(self.board, fresh)
            self.board.retain_persistent_media(fresh)
            return fresh
        self.power = SessionPower(cold_board)
        self._still_capture_profile = None
        self._init_inputs()

    def enable_still_capture(self, profile):
        from .still_capture import StillCapture
        if self._still_capture_profile != profile:
            self._still_capture = StillCapture(self, profile=profile)
            self._still_capture_profile = profile

    def _init_inputs(self):
        board = self.board
        from tools.x70_buttons import KEY_TABLE, BUTTONS
        self.key_names = {}
        self._input_positions = {}
        self._host_scene = None
        self._lcd_output_selected = False
        self._still_capture = None
        if self._still_capture_profile is not None:
            from .still_capture import StillCapture
            self._still_capture = StillCapture(self, profile=self._still_capture_profile)
        for name, (identifier, _address) in (KEY_RECORDS | GPIO_KEY_RECORDS).items():
            matches = [key.name for key in KEY_TABLE.values()
                       if key.event == identifier and key.name in BUTTONS]
            if len(matches) != 1:
                raise ValueError('Ambiguous Testbed parser binding for ' + name)
            self.key_names[name] = matches[0]

    def physical_input(self, action, options):
        if not self.power.on:
            raise ValueError('Switch the session power on before another input')
        if self.board.failure or self.execution_error:
            raise ValueError('Restore after stopped execution before another input')
        from fujimod.remote import control
        remote = self.remote().blocking
        deadline = self.board.virtual_ticks + 36_000_000
        state = dict(held=sorted(name for name, position in self._input_positions.items()
                                 if position not in ('released', 'OFF', 'normal')),
                     positions=dict(self._input_positions))
        if action == 'press' and set(options) in ({'id'}, {'id', 'stage'}):
            identifier = options['id']
            stage = options.get('stage')
            remote.set_input(control(identifier), 'stage' if stage else 'pressed', deadline=deadline,
                             stage=stage)
            self._input_positions[identifier] = stage or 'pressed'
        elif action == 'release' and set(options) == {'id'}:
            identifier = options['id']
            remote.set_input(control(identifier), 'released', deadline=deadline)
            self._input_positions[identifier] = 'released'
        elif action == 'set_position' and set(options) == {'id', 'position'}:
            identifier, position = options['id'], options['position']
            remote.set_input(control(identifier), 'position', position=position, deadline=deadline)
            self._input_positions[identifier] = position
            if options['id'] == 'lcd_tilt_switch':
                self._lcd_output_selected = True
        elif action == 'rotate' and set(options) == {'id', 'steps'}:
            identifier = options['id']
            remote.turn(control(identifier), options['steps'], deadline=deadline)
        elif action == 'touch' and set(options) == {'id', 'phase', 'x', 'y'}:
            identifier = control(options['id'])
            phase = options['phase']
            if phase == 'press':
                remote.touch_start(identifier, options['x'], options['y'], deadline=deadline)
            elif phase == 'drag':
                remote.touch_move(identifier, options['x'], options['y'], deadline=deadline)
            elif phase == 'release':
                remote.touch_end(identifier, deadline=deadline)
            else:
                raise ValueError('Invalid touch phase')
        else:
            raise ValueError('Invalid physical input action/options')
        state = dict(held=sorted(name for name, position in self._input_positions.items()
                                 if position not in ('released', 'OFF', 'normal')),
                     positions=dict(self._input_positions))
        if self._input_positions.get('shutter_button') in ('half', 'half_press'):
            state['shutter_stage'] = 'half'
        elif self._input_positions.get('shutter_button') in ('full', 'full_press'):
            state['shutter_stage'] = 'full'
        else:
            state['shutter_stage'] = None
        return dict(instructions=self.board.instructions, virtual_ticks=self.board.virtual_ticks,
                    failure=self.board.failure, execution_error=self.execution_error,
                    physical_inputs=state, physical_input_queue=None)

    def power_off(self):
        self.power.power_off()
        return self.sample()

    def power_on(self):
        # Keep physical dial levels across a cold boot, while releasing
        # momentary buttons. Peripheral/firmware state comes from the factory.
        positions = {name: position for name, position in self._input_positions.items()
                     if position not in ('released', 'pressed', 'half', 'full', 'half_press', 'full_press')}
        lcd_output = self._lcd_output_selected
        self._close_remote()
        board = self.power.power_on()
        if board is not None:
            output = self.output
            super().__init__(board, None, options=board._factory_options, frame_format=self.frame_format)
            self.output = output
            self._init_inputs()
            self._input_positions = {}
            for name, position in positions.items():
                self.physical_input('set_position', {'id': name, 'position': position})
            self._lcd_output_selected = lcd_output
        return self.sample()

    def set_sensor_scene(self, width, height, rgb, *, white_luminance=None):
        if not self.power.on:
            raise ValueError('Switch the session power on before changing the scene')
        if self.board.failure or self.execution_error:
            raise ValueError('Restore after stopped execution before changing scene')
        return self.board.set_scene_rgb(width, height, rgb, white_luminance=white_luminance)

    def _prepare_live_models(self):
        from emulator.image_scaler import ImageScaler, PROFILE as SCALER_PROFILE
        from emulator.raw_conversion import RawConversionRegisters, PROFILE as RAW_PROFILE
        for implementation, profile in ((ImageScaler,SCALER_PROFILE),(RawConversionRegisters,RAW_PROFILE)):
            existing = [d for d in self.board.devices if type(d) is implementation]
            if not existing:
                self.board.attach(implementation(self.board,profile=profile))
            elif len(existing) != 1 or existing[0].profile != profile:
                raise ValueError('Live input requires its checked '+implementation.__name__+' implementation')

    def use_analytic_scene(self):
        if not self.power.on:
            raise ValueError('Switch the session power on before changing the scene')
        return self.board.use_live_analytic()

    def configure_preview(self, policy):
        from .preview_cadence import PROFILE
        if policy['statistics_profile'] != PROFILE:
            raise ValueError('Unknown X70 browser statistics policy')
        return self.board.configure_live_preview(policy)

    def key(self, options):
        if not self.power.on:
            raise ValueError('Switch the session power on before another key')
        if any(position not in ('released', 'OFF', 'normal') for position in self._input_positions.values()):
            raise ValueError('Release physical inputs before using a menu key')
        if not isinstance(options, dict) or set(options) != {'key'} or type(options['key']) is not str:
            raise ValueError('A queued key requires exactly one key name')
        name = ALIASES.get(options['key'].lower(), options['key'].lower())
        if name not in self.key_names:
            raise ValueError('Unknown menu key')
        if self.board.failure or self.execution_error:
            raise ValueError('Restore after the stopped execution before another input')
        if not self.inputs.availability()['ready']:
            raise ValueError('Stock input scanner is not ready')
        from fujimod.remote import control
        remote = self.remote().blocking
        reference = control(self.key_control(name))
        deadline = self.board.virtual_ticks + 36_000_000
        remote.set_input(reference, 'pressed', deadline=deadline)
        remote.set_input(reference, 'released', deadline=deadline)
        return self.sample(pixels=False)

    def _advance(self, limit, *, pause_at_tick=None):
        if not self.power.on:
            return
        capture = self._still_capture
        if capture is None:
            super()._advance(limit, pause_at_tick=pause_at_tick)
        else:
            target = self.board.instructions + limit
            while self.board.instructions < target:
                before = self.board.instructions, self.board.virtual_ticks
                try:
                    capture.pump()
                    count = min(1000 if capture.active else 200_000, target - self.board.instructions)
                    super()._advance(count, pause_at_tick=pause_at_tick)
                    if self.board.failure or self.execution_error:
                        break
                    capture.pump()
                except (ValueError, RuntimeError) as error:
                    self.execution_error = dict(type=type(error).__name__, error=str(error))
                    break
                if before == (self.board.instructions, self.board.virtual_ticks):
                    break
                if pause_at_tick is not None and self.board.virtual_ticks >= pause_at_tick:
                    break
    def sample(self, pixels=True, *, diagnostics=False):
        state = super().sample(pixels=pixels and self.power.on, diagnostics=diagnostics)
        from emulator.boards.connections import sample_connections
        state['connections'] = sample_connections(self.board, getattr(self.board, 'connection_profile', ()))
        state['power'] = self.power.state()
        state['capture'] = None if self._still_capture is None else self._still_capture.state()
        if not self.power.on:
            self.raw = bytes(720 * 480 * 3) if pixels else b''
            self.png = b''
            state['display'].update(width=720, height=480, pixel_format='rgb24',
                                    selected_instance=None, last_frame=None, frame_count=0,
                                    source='session power off')
        state['navigation'].update(
            render_supported=False, can_save_checkpoint=False,
            keys=list(self.key_names), input_transport='FujiMod remote',
            pending_inputs=0, active_input=None,
            physical_inputs=dict(positions=self._input_positions), physical_input_queue=None)
        return state

    def _present_frame(self, instance, frame):
        if self._lcd_output_selected:
            from .lcd_panel import present
            return present(self.board, instance, frame)
        return frame

    def _select_frame(self, frames):
        if self._lcd_output_selected:
            from .lcd_panel import lcd_instance
            selected = lcd_instance(self.board)
            return selected if selected in frames else None
        return super()._select_frame(frames)
