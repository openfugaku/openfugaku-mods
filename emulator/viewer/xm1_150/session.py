"""X-M1 1.50 stock menu session."""
from __future__ import annotations

import copy
import json
from pathlib import Path
import sys
from uuid import uuid4

from emulator.viewer.xm1_150.inputs import (MenuKey, XM1_KEY_NAMES, XM1_ALIASES, MenuInputs,
                                              setup_inventory)
from emulator.viewer.scanout_session import MAX_CONTINUATION, WarmScanoutSession

ROOT = Path(__file__).resolve().parents[3]
MAX_PHASE = MAX_CONTINUATION
DEFAULT_PULSE = 8_000_000

class Xm1MenuSession(WarmScanoutSession):
    """Warm viewer adapter; owner thread must serialize key/run/restore calls."""
    def __init__(self, board, output=None, *, options=None, observe=False, firmware=None, frame_source=None,
                 state_reader=None):
        if observe:
            raise ValueError('Instruction observers are not supported for X-M1 1.50')
        output = output or ROOT / '.tools/menu-probes' / uuid4().hex[:12]
        from emulator.viewer_support import for_firmware
        super().__init__(board, output, viewer=for_firmware('xm1-150'), options=options,
                         frame_source=frame_source, state_reader=state_reader)
        self.inputs = MenuInputs(board)
        if firmware is None:
            from tools import firmware_registry as registry
            selected = self.options.get('firmware_profile') or {}
            entry = registry.load(selected['firmware_id']) if selected.get('firmware_id') else registry.by_sha256(
                board.manifest['source_sha256'])
            firmware = dict(filename=entry['source']['filename'], sha256=entry['source']['sha256'],
                            model=entry['model'], version=entry['version'],
                            modified=entry['source']['sha256'] != registry.load('xm1-150')['source']['sha256'])
        self.firmware = dict(firmware, can_replace=True)
        from tools.emulator.prepare.provenance import provenance
        self._execution_provenance = provenance()

    @classmethod
    def cold_boot(cls, options, output, *, firmware):
        from emulator.browser_factory import make_board
        board = None
        output = Path(output)
        try:
            board = make_board(**options)
            session = cls(board, output, options=options, firmware=firmware)
            board.run(80_002_000, pause_after=80_000_000)
            if board.failure is not None:
                raise RuntimeError(str(board.failure))
            session.save_checkpoint()
            session.sample()
        except Exception as error:
            output.mkdir(parents=True, exist_ok=True)
            diagnostics = output / 'boot-failure.json'
            diagnostics.write_text(json.dumps({
                'firmware': firmware, 'instructions': None if board is None else board.instructions,
                'virtual_ticks': None if board is None else board.virtual_ticks,
                'failure': None if board is None else board.failure,
                'exception': {'type': type(error).__name__, 'error': str(error)}}, indent=2) + '\n')
            raise ValueError(f'Firmware boot failed: {error}; private diagnostics: {diagnostics.resolve()}') from error
        return session

    def replace_firmware(self, source, filename):
        if not self.firmware['can_replace']:
            raise ValueError('Firmware selection is unavailable for this session')
        from tools.firmware_registry import prepare_xm1_viewer
        selected = self.board.profile
        profile, identity = prepare_xm1_viewer(source, filename, **selected.run_selection.parameters)
        options = dict(self.board._factory_options)
        options['firmware_profile'] = profile
        replacement = type(self).cold_boot(
            options, self.output.parent / ('firmware-' + uuid4().hex), firmware=identity)
        self.__dict__ = replacement.__dict__
        return self.state

    def sample(self, pixels=True):
        state = super().sample(pixels)
        state['execution_backend'].update(
            provenance=copy.deepcopy(self._execution_provenance),
            metrics=self.board._native.metrics())
        state['firmware'] = copy.deepcopy(self.firmware)
        availability = self.inputs.availability()
        ready = (availability['ready'] and self.board.failure is None
                 and self.execution_error is None)
        input_state = self.inputs.current_state(ready=availability['ready'])
        state['navigation'] = {
            'supported': True,
            'keys': list(XM1_KEY_NAMES), 'aliases': dict(XM1_ALIASES),
            'default_hold_instructions': DEFAULT_PULSE,
            'default_release_instructions': DEFAULT_PULSE,
            'max_instructions_per_phase': MAX_PHASE,
            'checkpoint_present': self.checkpoint is not None,
            'can_save_checkpoint': ready and input_state['inputs_released'],
            'ready': ready, 'can_input': ready, 'input_readiness': availability,
            'render_supported': True,
            **input_state,
            'limits': 'External ADC/GPIO levels and source-bound sub-command Gray cycles; electrical timing and clockwise sense are unmeasured.',
            'unsupported_inputs': 'Main command-dial rotation is not bound to this input adapter.',
            'observer_supported': False}
        if getattr(self, '_last_render_settle', None) is not None:
            state['navigation']['render_settle'] = copy.deepcopy(self._last_render_settle)
        return state

    def run(self, options):
        # Sampling preserves the last render-settle result until continuation or restore.
        if isinstance(options, dict) and (options.get('restore') is True or
                type(options.get('limit')) is int and options['limit'] > 0):
            self._last_render_settle = None
        return super().run(options)

    def key(self, options):
        if not isinstance(options, dict) or set(options) - {
                'key', 'hold_instructions', 'release_instructions', 'settle_instructions', 'render'}:
            raise ValueError('Unknown menu key options')
        render = options.get('render', False)
        if type(render) is not bool:
            raise ValueError('Render must be a boolean')
        if render and 'settle_instructions' in options:
            raise ValueError('Render settling cannot be combined with settle_instructions')
        key = MenuKey.parse(options.get('key'))
        budgets = [options.get('hold_instructions', DEFAULT_PULSE),
                   options.get('release_instructions', DEFAULT_PULSE),
                   options.get('settle_instructions', 0)]
        if any(type(value) is not int or not minimum <= value <= MAX_PHASE
               for value, minimum in zip(budgets, (1, 1, 0))):
            raise ValueError(f'Hold/release must be 1..{MAX_PHASE}; settle 0..{MAX_PHASE}')
        if key in (MenuKey.DIAL_LEFT, MenuKey.DIAL_RIGHT) and budgets[0] < 4:
            raise ValueError('Sub-command rotation hold must allow all four GPIO phases')
        if self.board.failure is not None or self.execution_error is not None:
            raise ValueError('Restore the checkpoint before another input after a strict stop')
        availability = self.inputs.availability()
        if not availability['ready']:
            raise ValueError(availability['reason'])
        if render:
            from .render import MenuRenderSettle
            pulse = {name: options[name] for name in ('hold_instructions', 'release_instructions')
                     if name in options}
            return MenuRenderSettle(self, press=lambda name: self.key({'key': name, **pulse})).key(
                {'key': options['key']})
        try:
            self.inputs.press(key)
            phase_budget, remainder = divmod(budgets[0], self.inputs.phase_count)
            for phase in range(self.inputs.phase_count):
                if phase:
                    self.inputs.phase(phase)
                phase_limit = phase_budget + (phase < remainder)
                if self.inputs.phase_count == 1:
                    self.run({'limit': phase_limit, 'pixels': False})
                else:
                    from fujimod.emulator.waits import wait_until
                    def ready():
                        if observe := getattr(self, '_wait_observe', None):
                            observe()
                        return (self.board.failure is not None or self.execution_error is not None
                                or self.inputs.phase_acknowledged())
                    wait_until(self.board, ready, 'X-M1 sub-command GPIO phase', instruction_limit=phase_limit)
                if self.board.failure is not None or self.execution_error is not None:
                    break
        finally:
            self.inputs.release()
        if self.board.failure is not None or self.execution_error is not None:
            return self.sample()
        state = self.run({'limit': budgets[1]})
        if budgets[2] and self.board.failure is None and self.execution_error is None:
            state = self.run({'limit': budgets[2]})
        return state

    def checkpoint_current(self, options):
        """Replace the host restore point without advancing or changing inputs."""
        if options != {}:
            raise ValueError('Set checkpoint takes an empty options object')
        if self.board.failure is not None or self.execution_error is not None:
            raise ValueError('Restore before replacing the checkpoint after a strict stop')
        availability = self.inputs.availability()
        if not availability['ready']:
            raise ValueError(availability['reason'])
        if not self.inputs.current_state()['inputs_released']:
            raise ValueError('Release the key before replacing the checkpoint')
        self.save_checkpoint()
        return self.sample()


    def print_state(self, state=None):
        state = state or self.sample()
        navigation = state['navigation']
        menu = navigation['current_menu']
        print(f'instructions={self.board.instructions} ticks={self.board.virtual_ticks}'
              f' failure={state["failure"]} error={self.execution_error}', flush=True)
        print(f'  ADC={navigation["adc_samples"]} pressed={navigation["pressed"]}'
              f' UI={state["ui"]["mode"]}/{state["ui"]["pending"]}/{state["ui"]["busy"]}'
              f' menu={menu["pointer"]:#x} id={menu["menu_id"]} type={menu["type_code"]}'
              f' setting={menu["setting_id"]} cursor={menu["cursor"]}'
              f' subcursor={menu["subcursor"]} visible={menu["visible_count"]}'
              f' selected={menu.get("selected_item")}')
        frame = state['display']['last_frame'] or {}
        print(f'  frame={frame.get("source")} output={self.output}')
        print('  Frame geometry and retained menu pointer alone do not establish visible menu coverage.', flush=True)

    def print_inventory(self):
        inventory = setup_inventory(self.board)
        roots = set(item['child_pointer'] for item in inventory['tabs'])
        print(f'SETUP static candidates: tabs={len(inventory["tabs"])} nodes={len(inventory["nodes"])}')
        for node in inventory['nodes']:
            if node['pointer'] in roots:
                print(f'  root={node["pointer"]:#x} id={node["menu_id"]:#x}'
                      f' kind={node["kind"]} raw_items={len(node["raw_items"])}')
                for item in node['raw_items']:
                    print(f'    index={item["index"]} value={item["value"]:#x} child={item["child_pointer"]:#x}')
        print(inventory['limits'], flush=True)

    def interactive(self):
        self.print_state()
        print('Commands: key NAME, run COUNT, state, inventory, checkpoint, restore, ram HEX COUNT, quit.', flush=True)
        for line in sys.stdin:
            fields = line.split()
            try:
                if fields == ['quit']:
                    break
                if len(fields) == 2 and fields[0] == 'key':
                    self.print_state(self.key({'key': fields[1]}))
                elif len(fields) == 2 and fields[0] == 'run':
                    limit = int(fields[1], 0)
                    if not 0 <= limit <= MAX_PHASE:
                        raise ValueError(f'Interactive continuation must be 0..{MAX_PHASE}')
                    self.print_state(self.run({'limit': limit}))
                elif fields == ['state']:
                    self.print_state()
                elif fields == ['inventory']:
                    self.print_inventory()
                elif fields == ['checkpoint']:
                    self.checkpoint_current({})
                    self.print_state()
                elif fields == ['restore']:
                    self.print_state(self.run({'limit': 0, 'restore': True}))
                elif len(fields) == 3 and fields[0] == 'ram':
                    from .inputs import _xm1_raw
                    address, count = int(fields[1], 16), int(fields[2], 0)
                    if not 0 < count <= 256:
                        raise ValueError('RAM read must be 1..256 bytes')
                    print(f'{address:#x}: {_xm1_raw(self.board, address, count).hex()}', flush=True)
                else:
                    raise ValueError('Unknown command')
            except Exception as error:
                print(f'{type(error).__name__}: {error}', flush=True)
