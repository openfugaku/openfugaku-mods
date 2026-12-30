"""Lens checks of the X-T4 2.12 stock walkthroughs: the fitted lens's record, its aperture and its focus.

The firmware's addresses and wrappers are `lens.json` (static, X-T4 2.12). The record, the body's focus and aperture
read-backs and the lens tables are RAM reads, and the lens link's state is the device state of its SPI connector.
The stock AE and AF run through the shutter's half press (`shooting.py`), and the lens commands are read at the
wrappers' entries as instruction points, which write nothing. Nothing here writes guest memory.
"""
import json
from contextlib import ExitStack
from pathlib import Path

LENS = Path(__file__).with_name('lens.json')
# The lens link's power states (x_mount `Power`): a serving lens answers the body's frames.
SERVING = ('busy', 'ready', 'released')
# Guest seconds after the release before the body's last read-back (its AF and AE finish before the release).
SETTLE_SECONDS = 0.3


class Lens:
    """Mixin of `XT4Camera`: the lens checks of the stock `lens` stage."""

    def _lens_facts(self):
        if getattr(self, '_lens_located', None) is None:
            self._lens_located = json.loads(LENS.read_text())
        return self._lens_located

    def _lens_read(self, field, signed=False):
        return int.from_bytes(self.read(field['address'], field['width']), 'little', signed=signed)

    def _lens_state(self):
        """The lens link's state as the SPI connector reports it (`device_states`), at the path `lens.json` names."""
        located = self._lens_facts()
        states = json.loads(self.board.native.device_states(located['device']))
        if len(states) != 1:
            raise RuntimeError(f"Expected one {located['device']} lens connector, found {len(states)}")
        state = states[0]
        for key in located['device_state']:
            state = state[key]
        return state

    @staticmethod
    def _lens_power(state):
        kind = state['power']['kind']
        return dict(kind=kind, powered=kind != 'off', serving=kind in SERVING,
                    # A released lens holds ready high once its last motion has ended (x_mount `Port::ready_high`).
                    ready_high=kind in ('off', 'starting')
                    or (kind == 'released' and state.get('operation_until') is None))

    def observe_lens(self):
        """The lens record the body stored at startup and the body's own focus read-back.

        Present: the identification store holds a lens code and a registration that is not all 0xff. Initialized:
        the lens is powered, serving and released with no motion in flight, and the body holds the focus position
        of the lens's last focus report. Read only."""
        located = self._lens_facts()
        store = located['identification']
        record = self.read(store['address'], store['bytes'])
        start, end = store['registration']
        code = record[:store['code_bytes']].rstrip(b'\0')
        registered = any(byte != 0xff for byte in record[start:end])
        body_position = self._lens_read(located['focus_position'], signed=True)
        state = self._lens_state()
        power = self._lens_power(state)
        reported = state.get('reported_focus')
        shown = dict(present=bool(code) and registered,
                     initialized=power['powered'] and power['serving'] and power['ready_high']
                     and body_position == reported,
                     lens_code=code.decode('ascii', 'replace'), registered=registered,
                     model=record[0x10:0x50].split(b'\0')[0].decode('ascii', 'replace'),
                     body_focus_position=body_position, reported_focus_position=reported,
                     lens_focus_position=state['focus']['target'],
                     lens=dict(power=power, operation_until=state.get('operation_until')),
                     basis=located['basis'])
        if self.guide is not None:
            self.guide.report.setdefault('lens', []).append(shown)
        return shown

    def _lens_data(self, offset, size):
        """Bytes of the lens tables the body reads from its configuration store (a 4-byte ARM32 pointer)."""
        located = self._lens_facts()['data']
        base = int.from_bytes(self.read(located['store_pointer'], 4), 'little')
        return self.read(base + offset, size)

    def _lens_f_number(self, code):
        """F-number x 100 of an aperture code at the lens's zoom step, from the body's own tables (0x012f22c8)."""
        located = self._lens_facts()['data']
        index = self._lens_data(located['aperture_index'] + 31 * located['zoom_step'] + code, 1)[0]
        if index == 0xff:
            raise RuntimeError(f'The lens catalog has no F-number for aperture code {code}')
        return int.from_bytes(self._lens_data(located['f_numbers'] + 2 * index, 2), 'little')

    def _lens_aperture_code(self, raw):
        """0x012f2148: a raw read-back is the code c, or c + 31 (the alternate form) for c below the code count."""
        count = self._lens_data(self._lens_facts()['data']['aperture_code_count'], 1)[0]
        return raw - 31 if 31 <= raw < 31 + count else raw

    @staticmethod
    def _lens_paired(commands, final, read_back):
        """Each command with the body's read-back at the next command (or after the release)."""
        return [command[read_back] for command in commands[1:]] + [final[read_back]]

    def _lens_read_backs(self):
        located = self._lens_facts()
        return dict(aperture_read_back=self._lens_read(located['aperture_read_back']),
                    focus_read_back=self._lens_read(located['focus_position'], signed=True))

    def _lens_trace(self, mode):
        """Half press S1 in `mode` and return the lens commands and the body's read-backs, as (events, final
        read-backs, shutter input index). Each event holds the registers its wrapper was called with and the
        read-backs at that call. The press holds S1 for the AF timeout (lens.json af_result.timeout_seconds) and
        then releases. Nothing is written."""
        from fujimod.emulator import registers
        located = self._lens_facts()
        points = {located['aperture_command']['entry']: 'aperture',
                  located['focus_commands']['target_entry']: 'focus',
                  located['focus_commands']['stop_entry']: 'focus-stop'}
        board = self.board
        if board.instruction_observer is not None:
            raise RuntimeError('Another instruction observer is armed on the board')
        self.select_capture_mode('still')
        self._settle(self._execution['quiet_instructions'])
        self.set_focus_mode(mode)
        events = []

        def observe(cpu, core, pc):
            kind = points.get(pc)
            if kind is None:
                raise RuntimeError(f'Unexpected X-T4 instruction point {pc:#x}')
            values = {f'r{number}': cpu.reg_read(getattr(registers, f'R{number}')) for number in range(4)}
            events.append(dict(kind=kind, values=values, instructions=board.instructions,
                               **self._lens_read_backs()))

        with ExitStack() as trace:
            board.instruction_observer = observe
            trace.callback(setattr, board, 'instruction_observer', None)
            for core in range(len(board.cpus)):
                board.instruction_points(core, list(points))
                trace.callback(board.instruction_points, core, [])
            pad, index = self._hold('shutter_half', 0)
            release = trace.enter_context(ExitStack())
            release.callback(self._release, 'shutter_half', pad)
            end = board.instructions + round(located['af_result']['timeout_seconds'] * 1e9)
            while board.instructions < end:
                self._run(self._execution['step_instructions'])
            release.close()
            self._run_for(round(SETTLE_SECONDS * 1e9))
            final = self._lens_read_backs()
        return events, final, index

    def exercise_lens_aperture(self):
        """A half press: the stock AE commands the lens aperture (wrapper 0x012eff98, family 0x62) and the body reads
        the lens's aperture back (family 0x22). Both are given as F-numbers x 100 through the body's lens tables."""
        located = self._lens_facts()
        events, final, index = self._lens_trace(located['aperture_command']['focus_mode'])
        commands = [event for event in events if event['kind'] == 'aperture']
        if not commands:
            raise RuntimeError('The half press commanded no lens aperture')
        codes = [(command['values']['r1'] & 0xfff) >> 6 for command in commands]
        observed = [self._lens_aperture_code(raw)
                    for raw in self._lens_paired(commands, final, 'aperture_read_back')]
        changed = dict(native_inputs=[dict(control='shutter_half', stage='half_press', input_index=index)],
                       commanded_codes=codes, observed_codes=observed,
                       commanded_positions=[self._lens_f_number(code) for code in codes],
                       observed_positions=[self._lens_f_number(code) for code in observed],
                       unit='F-number x 100', basis=located['basis_aperture'],
                       limits='The stock AE chose the apertures; the lens is the emulator model (no optics)')
        if self.guide is not None:
            self.guide.report.setdefault('lens_aperture', []).append(changed)
        return changed

    def exercise_lens_focus(self):
        """A half press in AF-S: the stock AF drives the lens focus (wrappers 0x012efd68 and 0x012efcc8) and the body
        reads the position back (family 0x21).

        A positioned drive (r3 / the stop's r2 set) moves the lens to its target; its read-back is the position the
        body reads at the next drive or after the release. A sweep (not positioned) is the contrast scan's move
        toward its end at the drive's speed; each sweep must move the lens. Nothing is faked: when the AF commands
        no positioned drive, this raises."""
        located = self._lens_facts()
        events, final, index = self._lens_trace('afs')
        drives = []
        for event in events:
            if event['kind'] == 'focus':
                target, positioned = event['values']['r2'] & 0xffff, event['values']['r3'] & 0xff != 0
            elif event['kind'] == 'focus-stop':
                target, positioned = event['values']['r1'] & 0xffff, event['values']['r2'] & 0xff != 0
            else:
                continue
            drives.append(dict(event, target=target - 0x10000 if target & 0x8000 else target,
                               positioned=positioned))
        if not drives:
            raise RuntimeError('The half press commanded no lens focus drive')
        reached = self._lens_paired(drives, final, 'focus_read_back')
        positioned = [(drive, seen) for drive, seen in zip(drives, reached) if drive['positioned']]
        sweeps = [dict(speed=drive['values']['r1'] & 0xffff, start=drive['focus_read_back'], end=seen)
                  for drive, seen in zip(drives, reached) if not drive['positioned']]
        if not positioned:
            raise RuntimeError('The half press commanded no positioned lens focus drive')
        for sweep in sweeps:
            if sweep['end'] == sweep['start']:
                raise RuntimeError(f'A stock AF sweep did not move the lens: {sweep}')
        changed = dict(native_inputs=[dict(control='shutter_half', stage='half_press', input_index=index)],
                       commanded_positions=[drive['target'] for drive, _ in positioned],
                       observed_positions=[seen for _, seen in positioned],
                       sweeps=sweeps,
                       unit='lens focus position units', basis=located['basis_focus'],
                       limits='The stock AF chose the targets; the lens is the emulator model (no optics)')
        if self.guide is not None:
            self.guide.report.setdefault('lens_focus', []).append(changed)
        return changed
