"""X70 1.10 menu completion from stock task and display RAM only."""
from __future__ import annotations
import struct
from emulator.viewer.render_memory import MemoryRenderSettle
from emulator.viewer.task_table import TaskTable
from emulator.viewer.vglib_memory import VglibMemory, VglibLayout

MAX_SETTLE = 90_000_000
MAX_CHUNK = 3_000_000
DEFAULT_CHUNK = 1_000_000

TASK_ENTRIES = {'uilib': 0x19d77d4, 'vglib': 0x973008, 'main_ui': 0xf87a9c, 'keytimer': 0x943a90}
# 19D772C receives the packet; CA6 is its byte token, not a monotonic counter.
# 19D52F0/19D5850 set current_page before constructing/rendering the page.
FIELDS = {
    'pending_render': (0xcbd6c8, 4),
    'copied_command': (0x18d0ca4, 2), 'packet_token': (0x18d0ca6, 1),
    'initialized': (0x18d0cec, 1), 'page_kind': (0x18d0d00, 1),
    'page_gate': (0x18d0d02, 1), 'display_suppression': (0x18d0de0, 4),
    'current_page': (0x18d10c8, 2),
    'sender_token': (0x15f6314, 1), 'consumer_token': (0x15ea6dc, 1),
    'sender_command': (0x17d22b0, 2),
    # 1B36330 submits real VGLIB5902; 1B36104 clears busy/callback.
    'batch_busy': (0xca41a0, 4), 'batch_callback': (0xca41a4, 4),
    'commands_dirty': (0xca41ac, 4), 'display_pending': (0xca41b0, 4),
    'ui_mode': (0xcbd3e0, 4), 'ui_pending': (0xcbd3ec, 4),
    'ui_busy': (0xcbf3a0, 4),
    'menu_pointer': (0xc90900, 4), 'cursor': (0xc90908, 4),
    'subcursor': (0xc9090c, 4),
    'render_transition_active': (0xc29ccc, 4),
    'stock_buffer_index': (0xc29df0, 1),
}
# These fields affect the gates or packet/context checks. The remaining
# fields are diagnostics, not reasons to wake a frame wait during drawing.
WAIT_FIELDS = frozenset((
    'copied_command', 'packet_token', 'initialized', 'display_suppression',
    'current_page', 'sender_token', 'consumer_token', 'sender_command',
    'ui_mode', 'ui_pending', 'ui_busy', 'menu_pointer', 'cursor', 'subcursor',
    'batch_busy', 'batch_callback', 'commands_dirty', 'display_pending', 'render_transition_active',
))
WATCHED_FIELDS = {name: span for name, span in FIELDS.items() if name in WAIT_FIELDS}
DIAGNOSTIC_FIELDS = {name: span for name, span in FIELDS.items() if name not in WAIT_FIELDS}


def _ram(address, size):
    physical = address & ~0x40000000 if 0x40000000 <= address < 0x60000000 else address
    return 0 < physical and 0 < size and physical + size <= 0x20000000


def read_render_state(board, *, watch_ui=True):
    """Read bounded paused-board state, without sampling any MMIO endpoint."""
    def raw(address, size, cpu=0):
        result = bytes(board.read_memory(address, size, cpu_id=cpu))
        if len(result) != size:
            raise ValueError('Truncated menu render diagnostic read')
        return result

    def raw_many(ranges, cpu=0):
        if not ranges:
            return []
        results = board.read_memory_many(ranges, cpu_id=cpu)
        if len(results) != len(ranges) or any(len(value) != size for value, (_, size) in zip(results, ranges)):
            raise ValueError('Truncated menu render diagnostic batch')
        return results

    def inspect(address, size, cpu=0):
        result = bytes(board.inspect_memory(address, size, cpu_id=cpu))
        if len(result) != size:
            raise ValueError('Truncated menu render task inspection')
        return result

    if watch_ui:
        result = {name: int.from_bytes(value, 'little') for name, value in
                  zip(WATCHED_FIELDS, raw_many(list(WATCHED_FIELDS.values())))}
    else:
        # Passive display witnesses need VGLIB's two commit phases. UI and
        # menu values still get fresh reads, but their unrelated task traffic
        # must not wake a shutter, card or remote-input wait. The screenshot
        # boundary uses the full UI read set before accepting any frame.
        result = {name:int.from_bytes(inspect(address,size),'little')
                  for name,(address,size) in WATCHED_FIELDS.items()}
    result.update((name, int.from_bytes(inspect(address, size), 'little'))
                  for name, (address, size) in DIAGNOSTIC_FIELDS.items())
    result.update(instructions=board.instructions, virtual_ticks=board.virtual_ticks)
    tasks = {}
    if not hasattr(board, '_x70_render_task_tables'):
        roles = {entry: (label,) for label, entry in TASK_ENTRIES.items()}
        board._x70_render_task_tables = {
            cpu: TaskTable(roles, lambda descriptor: descriptor if _ram(descriptor, 0x28) else None)
            for cpu in (0, 1)}
    # Same frozen TCB/descriptor layout as rec_state.task_state, without stacks,
    # hashes or a full state report. Limit traversal to two tables of <=128 rows.
    for cpu, address in ((0, 0xfff00364), (1, 0xfff003e8)):
        table, count = struct.unpack('<II', raw(address, 8, cpu))
        if not 1 <= count <= 128 or not _ram(table, count * 0x38):
            raise ValueError('Unconfigured stock task table; render barrier unavailable')
        rows = inspect(table, count * 0x38, cpu)
        selected = board._x70_render_task_tables[cpu].selected(
            table, rows, lambda address, size: inspect(address, size, cpu))
        labels = {label for label, _, _ in selected}
        if len(labels) != len(selected) or labels & tasks.keys():
            raise ValueError('Ambiguous stock menu render task')
        # Subscribe to selected task identities and status. A main UI/UILIB
        # wait-record pointer changes on ordinary queue traffic; only VGLIB's
        # display wait record is consumed by the frame barrier.
        raw_many([(address, 4) for _, tcb, descriptor in selected
                  for address in (tcb + 8, descriptor + 8)], cpu)
        for label, tcb, _ in selected:
            wait_record = (raw(tcb + 20, 4, cpu) if label == 'vglib'
                           else rows[tcb - table + 20:tcb - table + 24])
            tasks[label] = {'cpu': cpu, 'tcb': tcb,
                            'status': rows[tcb - table + 12],
                            'wait_record': int.from_bytes(wait_record, 'little')}
    if set(tasks) != set(TASK_ENTRIES):
        raise ValueError('Main UI/UILIB/VGLIB/keytimer stock tasks are unavailable')
    statuses = ['vglib']
    if watch_ui and result['ui_pending'] == 0 and result['ui_busy'] == 0:
        statuses.extend(('keytimer', 'main_ui'))
        if tasks['main_ui']['status'] == 0x12:
            statuses.append('uilib')
    # Short circuit idle dependencies just as the predicate does: UILIB's
    # scheduler status cannot make a pending main UI operation idle.
    for cpu in (0, 1):
        raw_many([(tasks[label]['tcb'] + 12, 1) for label in statuses
                  if tasks[label]['cpu'] == cpu], cpu)
    result['tasks'] = tasks
    # Stable scanner bytes precede enqueueing the key event. The timer worker
    # must finish that callback before an old UI frame can qualify its input.
    result['ui_idle'] = (result['ui_pending'] == 0 and result['ui_busy'] == 0
                         and tasks['main_ui']['status'] == 0x12
                         and tasks['uilib']['status'] == 0x12
                         and tasks['keytimer']['status'] == 0x12)
    result['render_waiting'] = tasks['vglib']['status'] == 0x32
    return result


def _drained(probe):
    return (probe['ui_pending'] == 0 and probe['ui_busy'] == 0
            and probe['initialized'] == 1 and probe['display_suppression'] == 0
            and probe['tasks']['main_ui']['status'] == 0x12)


def osd_memory(board):
    # Stock 7dd5b358...: render_state, display_saved_bank, LCD source and
    # bridge mode. These are guest RAM addresses; no device API is queried.
    return VglibMemory(lambda address, size: board.read_memory(address, size, cpu_id=0),
                       lambda address, size: board.inspect_memory(address, size, cpu_id=0),
                       VglibLayout(0xc29c90, 0xc651f4, 0xc6431c, 0xc64338, 0xc92424, 0x973a6c, 0xc923d0))


def memory_state(board):
    """Walkthrough status from guest RAM; no device snapshots or scanout."""
    from .state import Reader, fsm_state
    reader = Reader(board)
    ui = dict(mode=reader.value(0xcbd3e0), pending=reader.value(0xcbd3ec),
              busy=reader.value(0xcbf3a0),
              rec_init=fsm_state(reader, 'ui', 24, 'REC initialization'))
    return dict(instructions=board.instructions, virtual_ticks=board.virtual_ticks,
                failure=board.failure, ui=ui, main_flags=hex(reader.value(0x162bddc)),
                rec_initialization_idle=ui['mode'] == 3 and ui['pending'] == 0
                    and ui['busy'] == 0 and ui['rec_init'].get('state') == 0
                    and 'error' not in ui['rec_init'])


class MenuRenderSettle(MemoryRenderSettle):
    def __init__(self, session, *, press, probe=None, memory=None):
        from .inputs import ALIASES, KEY_NAMES
        super().__init__(session, press=press,
            probe=probe or (lambda: read_render_state(session.board)),
            memory=memory or osd_memory(session.board), keys=KEY_NAMES, aliases=ALIASES,
            max_settle=MAX_SETTLE, max_chunk=MAX_CHUNK)
