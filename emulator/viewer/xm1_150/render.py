"""X-M1 1.50 menu completion from stock task and display RAM only."""
from __future__ import annotations
import struct
from emulator.viewer.xm1_150.state import MemoryField, XM1_TASK_ENTRIES as ENTRY_ROLES, XM1_TASK_TABLES as TASK_TABLES, ram_range
from emulator.viewer.render_memory import MemoryRenderSettle
from emulator.viewer.vglib_memory import VglibMemory, VglibLayout

XM1_MAX_SETTLE = 90_000_000
XM1_MAX_CHUNK = 3_000_000
XM1_DEFAULT_CHUNK = 1_000_000
XM1_TASK_ENTRIES = {role.value: entry for entry, role in ENTRY_ROLES.items()}
# 011090A4 receives the packet; 00DB6628 advances the sender byte token.
# 01177C9C submits the batch; 01177760 clears busy and the callback.
XM1_FIELDS = {
    'copied_command': MemoryField(0x15e46d0, 2), 'packet_token': MemoryField(0x15e46d2, 1),
    'initialized': MemoryField(0x15e470d, 1), 'display_suppression': MemoryField(0x15e4820),
    'sender_token': MemoryField(0x14e32bc, 1), 'consumer_token': MemoryField(0x14e3338, 1),
    'sender_command': MemoryField(0x14e32ba, 2),
    'batch_busy': MemoryField(0x95a69c), 'batch_callback': MemoryField(0x95a6a0),
    'commands_dirty': MemoryField(0x95a6a8), 'display_pending': MemoryField(0x95a6ac),
    'ui_mode': MemoryField(0x9500ec), 'ui_pending': MemoryField(0x9500f8),
    'ui_busy': MemoryField(0x950110, 1),
    'menu_pointer': MemoryField(0x9571d0), 'cursor': MemoryField(0x9571d8),
    'subcursor': MemoryField(0x9571dc),
    'render_transition_active': MemoryField(0x8e20d4),
    'stock_buffer_index': MemoryField(0x8e21f8, 1),
}


def read_render_state(board):
    """Read bounded paused-board state, without sampling any MMIO endpoint."""
    def raw(address, size, cpu=0):
        result = bytes(board.read_memory(address, size, cpu_id=cpu))
        if len(result) != size:
            raise ValueError('Truncated menu render diagnostic read')
        return result

    result = {name: int.from_bytes(raw(field.address, field.size), 'little')
              for name, field in XM1_FIELDS.items()}
    result.update(instructions=board.instructions, virtual_ticks=board.virtual_ticks)
    tasks, unavailable = {}, []
    for cpu, address in TASK_TABLES:
        try:
            table, count = struct.unpack('<II', raw(address, 8, cpu))
            if not 1 <= count <= 128 or not ram_range(table, count * 0x38):
                unavailable.append(f'CPU{cpu} task table is unloaded')
                continue
            rows = raw(table, count * 0x38, cpu)
            for index in range(count):
                words = struct.unpack_from('<14I', rows, index * 0x38)
                descriptor = words[2]
                if not ram_range(descriptor, 0x28):
                    continue
                desc = struct.unpack('<10I', raw(descriptor, 0x28, cpu))
                if not desc[9]:
                    continue
                for label, target in XM1_TASK_ENTRIES.items():
                    if desc[2] != target:
                        continue
                    if label in tasks:
                        unavailable.append(f'Ambiguous {label} task')
                    tasks[label] = {'cpu': cpu, 'tcb': table + index * 0x38,
                                    'status': words[3] & 0xff, 'wait_record': words[5]}
        except (ValueError, struct.error) as error:
            unavailable.append(f'CPU{cpu} task table unavailable: {error}')
    unavailable.extend(f'{label} task is unavailable' for label in XM1_TASK_ENTRIES if label not in tasks)
    result['tasks'] = tasks
    result['ready'] = not unavailable
    result['not_ready'] = unavailable
    result['ui_idle'] = (result.get('ready') and result['ui_pending'] == 0 and result['ui_busy'] == 0
                         and tasks['main_ui']['status'] == 0x12
                         and tasks['uilib']['status'] == 0x12)
    result['render_waiting'] = tasks.get('vglib', {}).get('status') == 0x32
    return result


def _xm1_drained(probe):
    return (probe.get('ready') and probe['ui_pending'] == 0 and probe['ui_busy'] == 0
            and probe['initialized'] == 1 and probe['display_suppression'] == 0
            and probe['tasks']['main_ui']['status'] == 0x12)


def osd_memory(board):
    # X-M1 1.50: mapped render_state/display_saved_bank literals and the
    # selection fields loaded by stock 6cfbe8 (the selection ABI differs).
    return VglibMemory(lambda address, size: board.read_memory(address, size, cpu_id=0),
                       lambda address, size: board.inspect_memory(address, size, cpu_id=0),
                       VglibLayout(0x8e2098, 0x96b9bc, 0x955b08, 0x955b20, 0x917f24, 0x6d7f30, 0x917ed8))


class MenuRenderSettle(MemoryRenderSettle):
    def __init__(self, session, *, press, probe=None, memory=None):
        from .inputs import XM1_ALIASES, XM1_KEY_NAMES
        super().__init__(session, press=press,
            probe=probe or (lambda: read_render_state(session.board)),
            memory=memory or osd_memory(session.board), keys=XM1_KEY_NAMES, aliases=XM1_ALIASES,
            max_settle=XM1_MAX_SETTLE, max_chunk=XM1_MAX_CHUNK)
