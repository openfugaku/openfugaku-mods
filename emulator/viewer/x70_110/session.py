"""X70 1.10 stock menu session."""
from __future__ import annotations

import copy
import json
import sys
from collections import Counter, deque

from emulator.viewer.x70_110.inputs import (ALIASES, KEY_NAMES, KEY_RECORDS, RELEASED, MenuInputs, current_menu, stock_setup_inventory)
from emulator.viewer.scanout_session import MAX_CONTINUATION, WarmScanoutSession

MAX_PHASE = 3_000_000

class X70MenuSession(WarmScanoutSession):
    """Warm viewer adapter; owner thread must serialize key/run/restore calls."""
    def __init__(self, board, output=None, *, options=None, observe=False, frame_format='png', frame_source=None,
                 state_reader=None):
        from emulator.viewer_support import for_firmware
        super().__init__(board, output, viewer=for_firmware('x70-110'), options=options,
                         frame_format=frame_format, frame_source=frame_source, state_reader=state_reader)
        self.inputs = MenuInputs(board)
        self.observed = deque(maxlen=32)
        self.counts = Counter()
        from tools.setup_menu_coverage import MenuCoverage
        self.coverage = MenuCoverage()
        self.inventory_initialized = False
        if observe:
            self._install_observer()

    def sample(self, pixels=True, *, diagnostics=True):
        state = super().sample(pixels, diagnostics=diagnostics)
        monitor = getattr(self.board, 'focalized_ui_frame_monitor', None)
        if monitor is not None:
            state['frame_performance'] = monitor.summary()
        availability = self.inputs.availability()
        if availability['ready'] and not self.inventory_initialized:
            from tools.setup_menu_coverage import MenuCoverage
            inventory = stock_setup_inventory(self.board.profile)
            self.coverage = MenuCoverage(node['pointer'] for node in inventory['nodes'])
            self.inventory_initialized = True
        ready = (availability['ready'] and self.board.failure is None
                 and self.execution_error is None)
        input_state = self.inputs.current_state(ready=availability['ready'])
        state['navigation'] = {
            'supported': True, 'render_supported': True,
            'keys': list(KEY_NAMES), 'aliases': dict(ALIASES),
            'default_hold_instructions': None,
            'default_release_instructions': None,
            'max_instructions_per_phase': MAX_PHASE,
            'checkpoint_present': self.checkpoint is not None,
            'can_save_checkpoint': ready and input_state['adc8_sample'] == RELEASED,
            'ready': ready, 'can_input': ready, 'input_readiness': availability,
            **input_state,
            # Menu metadata persists outside a menu and can precede its draw.
            # Only an explicit rendering observation may promote this ledger.
            'coverage': self.coverage.snapshot(),
            'limits': 'External ADC8 levels; a key pulse does not establish screen draw or setting success.'}
        state['navigation']['coverage'] = self.coverage.observe_state(state)
        if getattr(self, '_last_render_settle', None) is not None:
            state['navigation']['render_settle'] = copy.deepcopy(self._last_render_settle)
        return state

    def run(self, options):
        if isinstance(options, dict) and options.get('restore') is True:
            self._close_remote()
        # GET sampling preserves the last button result; a new continuation or
        # explicit restore supersedes it. The renderer records its result only
        # after its own bounded continuations finish.
        if isinstance(options, dict) and (options.get('restore') is True or
                type(options.get('limit')) is int and options['limit'] > 0):
            self._last_render_settle = None
        return super().run(options)

    def press(self, name, *, render=False, hold_instructions=0, settle_instructions=0):
        """Press and release the control bound to menu key ``name``.

        Input goes through the FujiMod remote: each edge returns once stock
        debounce accepts it. ``hold_instructions`` keeps the key held after
        acceptance; ``settle_instructions`` continues after the release.
        ``render`` waits for the finished OSD memory frame instead."""
        if type(render) is not bool:
            raise ValueError('Render must be a boolean')
        if render and (hold_instructions or settle_instructions):
            raise ValueError('Render settling cannot be combined with hold or settle continuations')
        if any(type(value) is not int or not 0 <= value <= MAX_PHASE
               for value in (hold_instructions, settle_instructions)):
            raise ValueError('Hold and settle continuations must be 0..3000000')
        control_id = self.key_control(name)
        if self.board.failure is not None or self.execution_error is not None:
            raise ValueError('Restore the checkpoint before another input after a strict stop')
        availability = self.inputs.availability()
        if not availability['ready']:
            raise ValueError(availability['reason'])
        if render:
            from .render import MenuRenderSettle
            return MenuRenderSettle(self, press=self.press).key({'key': name})
        self.counts.clear()
        self.observed.clear()
        pixels = not getattr(self, '_pixels_pending', False)
        if not self._remote_input(control_id, 'pressed'):
            return self.sample(pixels=pixels)
        if hold_instructions:
            self._advance(hold_instructions)
            if self.board.failure is not None or self.execution_error is not None:
                return self.sample(pixels=pixels)
        if self._remote_input(control_id, 'released') and settle_instructions:
            return self.run({'limit': settle_instructions})
        return self.sample(pixels=pixels)

    def key_control(self, name):
        """The physical control the catalog binds to a menu key name."""
        if type(name) is not str:
            raise ValueError('Unknown menu key')
        binding = self._key_bindings().get(ALIASES.get(name.lower(), name.lower()))
        if binding is None:
            raise ValueError('Unknown menu key')
        from tools.raw_exposure.remote import control_for_key
        return control_for_key(self._remote_facts(), binding)

    def _key_bindings(self):
        if getattr(self, '_bindings', None) is None:
            from emulator.viewer.camera_catalog import CameraCatalog
            self._bindings = dict(CameraCatalog.load('x70-110').data['inputs']['bindings'])
        return self._bindings

    def _remote_facts(self):
        if getattr(self, '_facts', None) is None:
            from tools.raw_exposure.remote import facts
            self._facts = facts()
        return self._facts

    def remote(self):
        """The FujiMod remote on this board, attached on first input."""
        if getattr(self, '_remote', None) is None:
            from tools.raw_exposure.remote import board_remote
            self._remote = board_remote(self.board, self._remote_facts(), observer=self._observe_remote_wait)
        return self._remote

    def _close_remote(self):
        if getattr(self, '_remote', None) is not None:
            self._remote.close()
            self._remote = None

    def _observe_remote_wait(self):
        """Deliver passive probes and run ``_wait_observe`` before remote waits."""
        from tools.raw_exposure.remote import deliver_instruction_event
        deliver_instruction_event(self.board)
        observe = getattr(self, '_wait_observe', None)
        if observe is None:
            return dict(stores=[], devices=[])
        native = self.board.native
        native.read_set_begin()
        try:
            observe()
        finally:
            reads = json.loads(native.read_set_end())
        return reads

    def _remote_input(self, control_id, state, *, seconds=3):
        """Apply one remote input; False after a strict stop, recorded here."""
        from fujimod.remote import control
        from tools.raw_exposure.remote import deliver_instruction_event
        try:
            self.remote().blocking.set_input(control(control_id), state,
                deadline=self.board.virtual_ticks + seconds * 12_000_000)
        except Exception as error:
            if self.board.failure is None:
                raise RuntimeError(f'Remote {control_id} {state}: {error}') from error
        finally:
            deliver_instruction_event(self.board)
        return self.board.failure is None and self.execution_error is None

    def checkpoint_current(self, options):
        """Replace the host restore point without advancing or changing inputs."""
        if options != {}:
            raise ValueError('Save screen takes an empty options object')
        if self.board.failure is not None or self.execution_error is not None:
            raise ValueError('Restore before replacing the checkpoint after a strict stop')
        availability = self.inputs.availability()
        if not availability['ready']:
            raise ValueError(availability['reason'])
        if self.inputs.current_state()['adc8_sample'] != RELEASED:
            raise ValueError('Release the key before replacing the checkpoint')
        self.save_checkpoint()
        return self.sample()

    def _install_observer(self):
        from emulator.viewer.ram_observation import RamObservation,dispatch_observer
        from fujimod.emulator.registers import R0
        board=self.board
        ranges=((0xb636b0,0xb637ac),(0xc9b23c,0xc9b391),(0xb650f0,0xb650f4),
                (0xca7d00,0xca7d04),(0xcb05d8,0xcb05e4),(0xc90900,0xc90919),
                (0xcbd6c8,0xcbd6cc),(0x15fccac,0x15fccae))
        identifiers={identifier for identifier,_ in KEY_RECORDS.values()}
        def event(row,label,value):
            self.counts[label]+=1
            self.observed.append((row['instructions'],row['pc'],label,value))
        def consume(row):
            physical,pc,value=row['physical'],row['pc']&~0x40000000,row['value']
            if row['source']=='cpu-read':
                if physical==0xca7d00 and pc==0x943a1c:self.counts['scans']+=1
                elif physical==0xcbd6c8 and pc==0x106b670 and value:event(row,'render_consume',value)
                return
            before=int.from_bytes(bytes(row['before']),'little')
            if pc==0x93fd38 and value&~0x80 in identifiers:event(row,'queue',value)
            elif physical==0xcb05d8 and value in identifiers:event(row,'UI_packet',value)
            elif physical==0x15fccac:event(row,'UI70_event',value)
            elif physical==0xcbd6c8 and before!=value:event(row,'render_request',value)
            elif 0xc90900<=physical<=0xc90918 and before!=value:event(row,'menu_field_'+hex(physical),value)
            elif 0xb636b0<=physical<=0xb637ab and (physical-0xb636b0)%28==21 and before!=value:
                event(row,'stable_key_'+hex(physical),value)
        self.ram_observation=RamObservation(board,ranges,consume)
        def dispatch(cpu,core,pc):
            packet=int.from_bytes(cpu.mem_read(cpu.reg_read(R0),4),'little')
            if packet&~0x80 in identifiers:
                event(dict(instructions=board.instructions,pc=pc),'dispatch',packet)
        dispatch_observer(board,dispatch)

    def print_state(self, state=None):
        state = state or self.sample()
        navigation = state['navigation']
        menu = navigation['current_menu']
        print(f'instructions={self.board.instructions} ticks={self.board.virtual_ticks}'
              f' failure={state["failure"]} error={self.execution_error}', flush=True)
        print(f'  ADC8={navigation["adc8_sample"]} pressed={navigation["pressed"]}'
              f' UI={state["ui"]["mode"]}/{state["ui"]["pending"]}/{state["ui"]["busy"]}'
              f' menu={menu["pointer"]:#x} id={menu["menu_id"]} type={menu["type_code"]}'
              f' setting={menu["setting_id"]} cursor={menu["cursor"]}'
              f' subcursor={menu["subcursor"]} visible={menu["visible_count"]}'
              f' selected={menu.get("selected_item")}')
        frame = state['display']['last_frame'] or {}
        print(f'  frame={frame.get("frame_sha256")} output={self.output}')
        print('  counts: ' + ' '.join(f'{name}={count}' for name, count in sorted(self.counts.items())))
        for instruction, pc, label, value in self.observed:
            print(f'  @{instruction} PC={pc:#x} {label}={value:#x}')
        print('  Frame identity and retained menu pointer alone do not establish visible menu coverage.', flush=True)

    def print_inventory(self):
        inventory = stock_setup_inventory(self.board.profile)
        roots = set(item['child_pointer'] for item in inventory['tabs'])
        print(f'SETUP static candidates: tabs={len(inventory["tabs"])} nodes={len(inventory["nodes"])}')
        for node in inventory['nodes']:
            if node['pointer'] in roots:
                print(f'  root={node["pointer"]:#x} id={node["menu_id"]:#x}'
                      f' rows_per_page={node["rows_per_page"]} raw_items={len(node["raw_items"])}')
                for item in node['raw_items']:
                    print(f'    index={item["index"]} value={item["value"]:#x} child={item["child_pointer"]:#x}')
        print(inventory['limits'], flush=True)

    def interactive(self):
        self.print_state()
        print('Commands: press NAME, run COUNT, state, inventory, checkpoint, restore, ram HEX COUNT, quit.', flush=True)
        for line in sys.stdin:
            fields = line.split()
            try:
                if fields == ['quit']:
                    break
                if len(fields) == 2 and fields[0] == 'press':
                    self.print_state(self.press(fields[1]))
                elif len(fields) == 2 and fields[0] == 'run':
                    limit = int(fields[1], 0)
                    if not 0 <= limit <= MAX_PHASE:
                        raise ValueError('Interactive continuation must be 0..3000000')
                    self.print_state(self.run({'limit': limit}))
                elif fields == ['state']:
                    self.print_state()
                elif fields == ['inventory']:
                    self.print_inventory()
                elif fields == ['checkpoint']:
                    self.save_checkpoint()
                    self.print_state()
                elif fields == ['restore']:
                    self.print_state(self.run({'limit': 0, 'restore': True}))
                elif len(fields) == 3 and fields[0] == 'ram':
                    from .inputs import _raw
                    address, count = int(fields[1], 16), int(fields[2], 0)
                    if not 0 < count <= 256:
                        raise ValueError('RAM read must be 1..256 bytes')
                    print(f'{address:#x}: {_raw(self.board, address, count).hex()}', flush=True)
                else:
                    raise ValueError('Unknown command')
            except Exception as error:
                print(f'{type(error).__name__}: {error}', flush=True)
