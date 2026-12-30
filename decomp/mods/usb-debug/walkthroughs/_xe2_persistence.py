"""Passive, hash-bound X-E2 CFGDATA observations for USB walkthroughs only."""
from contextlib import contextmanager
from unittest.mock import patch

FIRMWARE_SHA256 = 'd324e1475dd99d5ebace3bf689262df671829adb32262ba13cd9b0743ca99bb7'
# Exact stock instruction sites, not device behavior or execution continuations.
PROBES = {
    0x00944e58: ('flush_entry', 0xe92d4830),
    0x00944e7c: ('flush_return', 0xe8bd8830),
    0x00944d50: ('initial_bank_loaded', 0xe3a00501),
    0x00944d88: ('initial_signature_check', 0xe15b20b6),
    0x00944dac: ('invalid_bank_clear', 0xebfffecd),
    0x00944dcc: ('fixed_backup_loaded', 0xe24b0006),
    0x00944908: ('defaults_entry', 0xe92d4878),
    0x00944920: ('defaults_ram_cleared', 0xe30a3a28),
}
MAX_EVENTS = 64


class Diagnostic:
    def __init__(self, camera, guide, phase):
        self.camera, self.guide = camera, guide
        self.record = dict(firmware='xe2-411', firmware_sha256=FIRMWARE_SHA256,
            phase=phase, passive=True, events=[], counts={}, errors=[],
            limits='Initial physical bank block 931 is a placement receipt, not an authoritative post-write logical mapping. No guest writes, substitutions, or acceptance changes.')
        guide.report.setdefault('usb_debug_diagnostics', []).append(self.record)
        self.pending = {}

    def snapshot(self, board, role, **extra):
        row = dict(role=role, instructions=board.instructions,
                   virtual_ticks=board.virtual_ticks, **extra)
        try:
            base = int.from_bytes(board.read_memory(0x00bfd92c, 4, 0), 'little')
            row['cfgdata_base'] = hex(base)
            if base and (base & 0x3fffffff) + 0x204 <= 0x20000000:
                row['ram_f7_hex'] = bytes(board.read_memory(base + 0xf7, 1, 0)).hex()
                row['ram_signature_hex'] = bytes(board.read_memory(base + 0x202, 2, 0)).hex()
            medium = board.nand.medium()
            physical = 931 * 0x20000
            row['initial_physical_bank'] = dict(block=931, logical_input_index=41,
                f7_hex=bytes(medium.read(physical + 0xf7, 1)).hex(),
                signature_hex=bytes(medium.read(physical + 0x202, 2)).hex(),
                first_spare_hex=bytes(medium.spare(931 * 64))[:16].hex(),
                last_spare_hex=bytes(medium.spare(931 * 64 + 63))[:16].hex())
        except Exception as error:
            row['observation_error'] = type(error).__name__ + ': ' + str(error)[:160]
        if len(self.record['events']) < MAX_EVENTS:
            self.record['events'].append(row)
        return row

    def hit(self, board, cpu, core, address):
        from fujimod.emulator import registers
        role, expected = PROBES[address]
        counts = self.record['counts']
        counts[role] = counts.get(role, 0) + 1
        try:
            actual = int.from_bytes(board.read_memory(address, 4, core), 'little')
            if actual != expected:
                if len(self.record['errors']) < 8:
                    self.record['errors'].append(dict(role=role, pc=hex(address),
                        reason='running instruction differs', actual=hex(actual)))
                return
            extra = dict(core=core, pc=hex(address))
            if role == 'flush_entry':
                arguments = [cpu.reg_read(registers.R0), cpu.reg_read(registers.R1)]
                self.pending.setdefault((id(board), core), []).append(arguments)
                extra['arguments'] = arguments
            elif role == 'flush_return':
                stack = self.pending.get((id(board), core), [])
                extra['arguments'] = stack.pop() if stack else None
                result = cpu.reg_read(registers.R0)
                extra['storage_status_u32'] = result
                extra['storage_status_i32'] = result if result < 0x80000000 else result - 0x100000000
            self.snapshot(board, role, **extra)
        except Exception as error:
            if len(self.record['errors']) < 8:
                self.record['errors'].append(dict(role=role, error=type(error).__name__))

    @contextmanager
    def live(self):
        camera, board = self.camera, self.camera.board
        if board.instruction_observer != camera._breakpoint:
            self.record['errors'].append(dict(reason='foreign live observer; trace unavailable'))
            yield
            return
        probes = camera._probes
        callbacks = {}
        for address in PROBES:
            callback = lambda cpu, address=address: self.hit(
                board, cpu, next(index for index, view in enumerate(board.cpus) if view is cpu), address)
            callbacks[address] = callback
            probes.setdefault(address, []).append(callback)
        for core in (0, 1):
            board.native.instruction_points(core, sorted(probes))
        try:
            yield
        finally:
            for address, callback in callbacks.items():
                if callback in probes.get(address, []):
                    probes[address].remove(callback)
                    if not probes[address]:
                        probes.pop(address)
            if camera.board is board and board.instruction_observer == camera._breakpoint:
                for core in (0, 1):
                    board.native.instruction_points(core, sorted(probes))

    @contextmanager
    def isolated(self, board):
        previous = board.instruction_observer
        if previous is not None:
            self.record['errors'].append(dict(reason='foreign cold/OFF observer; trace unavailable'))
            yield
            return
        def observe(cpu, core, address):
            if address in PROBES:
                self.hit(board, cpu, core, address)
            if previous is not None:
                return previous(cpu, core, address)
        board.instruction_observer = observe
        for core in (0, 1):
            board.native.instruction_points(core, sorted(PROBES))
        try:
            yield
        finally:
            if board.instruction_observer is observe:
                for core in (0, 1):
                    board.native.instruction_points(core, [])
                board.instruction_observer = previous

    @contextmanager
    def cycle(self):
        from tools.bringup import strict_rec
        original_off = strict_rec.stock_power_off
        original_boot = self.camera._boot_native_board
        had_boot_override = '_boot_native_board' in self.camera.__dict__
        def power_off(board, *args, **kwargs):
            self.snapshot(board, 'before_off')
            with self.isolated(board):
                result = original_off(board, *args, **kwargs)
            self.snapshot(board, 'after_off')
            return result
        def boot(*, cold_observer=None, **kwargs):
            def cold(board):
                self.snapshot(board, 'fresh_before_retention')
                if cold_observer is not None:
                    cold_observer(board)
                self.snapshot(board, 'retained_before_first_instruction')
                # The boot executes synchronously before original_boot returns.
                self.cold_scope = self.isolated(board)
                self.cold_scope.__enter__()
            try:
                return original_boot(cold_observer=cold, **kwargs)
            finally:
                if hasattr(self, 'cold_scope'):
                    self.cold_scope.__exit__(None, None, None)
                    del self.cold_scope
        self.camera._boot_native_board = boot
        try:
            # One synchronous guide worker; restore the module binding on exit.
            with patch.object(strict_rec, 'stock_power_off', power_off):
                yield
        finally:
            if had_boot_override:
                self.camera._boot_native_board = original_boot
            else:
                del self.camera._boot_native_board
            self.snapshot(self.camera.board, 'after_cold_boot')


@contextmanager
def persistence_trace(camera, guide, phase):
    if (camera.catalog.firmware_id != 'xe2-411'
            or camera.document.get('firmware_sha256') != FIRMWARE_SHA256):
        yield
        return
    from tools.bringup.locators.firmware_image import FirmwareImage
    image = FirmwareImage('xe2-411')
    for address, (_, expected) in PROBES.items():
        if int.from_bytes(image.read(address, 4), 'little') != expected:
            raise ValueError('X-E2 diagnostic stock instruction pin differs')
    diagnostic = Diagnostic(camera, guide, phase)
    diagnostic.snapshot(camera.board, 'before_' + phase)
    with diagnostic.cycle() if phase == 'power_cycle' else diagnostic.live():
        try:
            yield
        finally:
            diagnostic.snapshot(camera.board, 'after_' + phase)


def _supported(firmware):
    if firmware != 'xe2-411':
        return False
    from tools import firmware_registry
    from emulator.viewer.camera_catalog import CameraCatalog
    from emulator.viewer.native_menu import NativeMenuCamera
    entry = firmware_registry.load(firmware)
    catalog = CameraCatalog.load(firmware, entry=entry)
    return (entry['source']['sha256'] == FIRMWARE_SHA256
            and issubclass(catalog.implementation('camera'), NativeMenuCamera))


def _cold_report(guide):
    traces = [row for row in guide.report.get('usb_debug_diagnostics', [])
              if row['phase'] == 'power_cycle']
    trace = traces[-1] if traces else {}
    events = trace.get('events', [])
    loads = [row for row in events if row['role'] == 'initial_bank_loaded']
    result = dict(initial_bank_loaded=loads,
        invalid_bank_clear_hits=trace.get('counts', {}).get('invalid_bank_clear', 0),
        fixed_backup_loaded_hits=trace.get('counts', {}).get('fixed_backup_loaded', 0),
        defaults_entry_hits=trace.get('counts', {}).get('defaults_entry', 0),
        errors=trace.get('errors', []), trace_available=bool(traces),
        source='Hash-bound passive stock instruction observations; no physical camera claim')
    return result
