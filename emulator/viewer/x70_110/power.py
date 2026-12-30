"""Observe terminal X70 stock shutdown without asking a stopped LCD to settle.

Matching stock syscont_stop_with_power_deadline (0x11e377c) programs the wake
deadline and calls gpio_reset_configuration at 0x11e3844. The verified store
at gpio_reset_configuration+0x58 (0x91d4e4) clears FFF88084 bit 0; the X-E2S
1.11 function is identical. The native power model then reports supply
off after its declared 100000-tick hold-release interval.
"""
from contextlib import contextmanager
from dataclasses import asdict
import json
from emulator.viewer.probe_table import ProbeTable

POWER_HOLD = 0xfff88084
RELEASE_OFFSET = 0x58
SUPPLY_OFF = 'supply off: power hold FFF88084 bit 0 released for 100000 ticks'


def supply_released(board):
    """Stock let go of the power hold and the supply went off after it."""
    clock, = json.loads(board.native.device_state_values('clock-control'))
    # The clock device clears this deadline after powering off the board.
    return clock['registers'][0x84 // 4] & 1 == 0 and clock['power_off_due'] is None


@contextmanager
def expect_interval_standby(camera):
    from fujimod._native.emulator import NativeError
    from fujimod.emulator import registers
    from tools.emulator.prepare.exr2 import BusAddress, BusOperation, BusRecordLimit, MmioWindow
    board = camera.board
    release_pc = camera.symbols['gpio_reset_configuration'] + RELEASE_OFFSET
    if bytes(board.read_memory(release_pc, 4, 0)) != bytes.fromhex('7b2f03e5'):
        raise ValueError('Stock power-hold release instruction differs')
    board.begin_mmio_watch((MmioWindow(BusAddress(POWER_HOLD), BusAddress(POWER_HOLD+4)),),
                           limit=BusRecordLimit(64))
    calls = []
    inventory = getattr(camera, 'inventory', None)
    if inventory is not None:
        from elftools.elf.elffile import ELFFile
        with (inventory.build / 'mods.elf').open('rb') as stream:
            matches = ELFFile(stream).get_section_by_name('.symtab').get_symbol_by_name('menu_post_slots') or []
            if len(matches) != 1:
                raise ValueError('Interval trace requires the private post slots')
            post_slots = matches[0]['st_value']
        for name in ('x70_menu_internal_posted', 'ui_machine_28_action_66_helper_0', 'ui_apply_record_capture_interval',
                     'ui_sys_alarm', 'ui_sys_start_timer', 'ui_restart_timer3_from_settings',
                     'ui_cancel_timer3', 'ui_timer3_expired',
                     'syscont_stop_with_power_deadline'):
            def observe(cpu, name=name):
                args = [cpu.reg_read(reg) for reg in (registers.R0, registers.R1, registers.R2, registers.LR)]
                if name == 'ui_machine_28_action_66_helper_0' and args[0] not in (0x83a, 0x816, 0x897):
                    return
                if name == 'ui_sys_start_timer' and (args[2] & 0x3fffffff) != camera.symbols['ui_timer3_expired']:
                    return
                if name == 'x70_menu_internal_posted' and (args[0] != 0x211 or args[1] >> 28 != 5):
                    return
                call = dict(name=name, args=args)
                if name == 'x70_menu_internal_posted':
                    call['callback'] = int.from_bytes(cpu.mem_read(post_slots + (args[1] & 15) * 12 + 8, 4), 'little')
                    call['phase'] = int.from_bytes(cpu.mem_read(camera.symbols['Focalized_sessionPhase'], 4), 'little')
                    call['animation'] = int.from_bytes(cpu.mem_read(camera.symbols['FM_FocalHost_animationRunning'], 4), 'little')
                if name == 'ui_restart_timer3_from_settings':
                    call['event'] = int.from_bytes(cpu.mem_read(camera.symbols['frame_policy'], 4), 'little')
                calls.append(call)
            address = camera.symbols[name]
            for alias in (0, 0x40000000):
                camera._probes.setdefault(address + alias, [])
                camera.__dict__.setdefault('_observation_probes', ProbeTable()).setdefault(address + alias, []).append(observe)
        for core in (0, 1):
            board.native.instruction_points(core, sorted(camera._probes))
    stopped = False
    try:
        yield
        try:
            from .walkthrough import TICKS_PER_SECOND
            camera.wait_until(lambda: False, 'stock supply shutdown', seconds=30,
                until_tick=board.virtual_ticks + 30*TICKS_PER_SECOND, track_frames=False)
        except NativeError as error:
            if str(error) != SUPPLY_OFF:
                raise
            stopped = True
        else:
            raise AssertionError('Stock did not shut down the supply')
    finally:
        transactions = board.end_mmio_watch()
        payload = camera.word(camera.symbols['syscont_event_state'] + 8)
        receipt = dict(stopped=stopped, calls=calls, payload=payload,
            wake_deadline=camera.word(payload + 8) if payload else 0,
            transactions=[dict(asdict(row), operation=row.operation.value) for row in transactions])
        camera.guide.report['power_off'] = receipt
    releases = [row for row in transactions if row.operation is BusOperation.WRITE
        and row.accepted and row.address == POWER_HOLD and row.width == 4
        and row.pc & 0x3fffffff == release_pc and not row.value & 1]
    if not releases:
        raise AssertionError('Supply shutdown lacks the stock power-hold release write')
    payload = camera.word(camera.symbols['syscont_event_state'] + 8)
    deadline = camera.word(payload + 8) if payload else 0
    if not deadline:
        raise AssertionError('Stock interval standby did not retain a wake deadline')
    receipt.update(verified=True, wake_deadline=deadline, release_pc=hex(release_pc))
    camera._terminal_power_off = receipt
