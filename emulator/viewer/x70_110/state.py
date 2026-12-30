"""Read-only stock REC/UI/RTOS evidence; a mode word is not boot completion.

Addresses and table layouts come from the frozen X70 1.10 ARM corpus.
Only host memory reads and passive snapshots are used. This module never
executes firmware, reads an MMIO endpoint, supplies a callback or seeds RAM.
"""
import copy
import struct

RAM_BYTES = 0x20000000
UI_MODES = {0: 'UI_MODE_NONE', 1: 'UI_MODE_POWON', 2: 'UI_MODE_POWON_LENSDET', 3: 'UI_MODE_REC',
            4: 'UI_MODE_PLAY', 5: 'UI_MODE_SETUP_REC', 6: 'UI_MODE_SETUP_PLAY',
            7: 'UI_MODE_WIFI', 8: 'UI_MODE_DPS', 9: 'UI_MODE_UPDATE',
            10: 'UI_MODE_PCUPDATE', 11: 'UI_MODE_PCUSBOFF', 12: 'UI_MODE_JIG',
            13: 'UI_MODE_SLEEP', 14: 'UI_MODE_POWOFF', 15: 'UI_MODE_FORCE_POWOFF'}
TASK_ENTRIES = {
    0xf87a9c: 'main UI', 0x11e11e8: 'SYS controller', 0x10fbb94: 'REC controller',
    0x96bac8: 'LCD/EVF', 0x96aabc: 'graphics', 0x9726c4: 'HDMI',
    0x973008: 'VGLIB', 0x19d77d4: 'UILIB', 0x12f5ce0: 'IMGDC',
    0x9dbf88: 'INITCONT', 0x9d9b30: 'overlay loader',
}
# label, address, byte count. No peripheral address is present in this list.
REGIONS = (
    ('ui_modes', 0xcbd3e0, 0x18), ('ui_execution', 0xcbc6b4, 0x14),
    ('ui_packet', 0xcb05d8, 0x10), ('ui_rec_init_tokens', 0xcbc760, 0x58),
    ('ui_rec_init_busy', 0xcbf3a0, 4), ('ui_system_operations', 0xca6cf0, 0x28),
    ('sys_packet', 0x15e5008, 0xc), ('sys_states', 0x16fd1d4, 0x18),
    ('sys_events', 0x15da550, 0x18), ('rec_packet', 0x15da570, 0x44),
    ('rec_states', 0x1624240, 0xc4), ('rec_events', 0x16f6e18, 0xc4),
    ('display_config', 0xc6430c, 0x100), ('image_shadows', 0xc651f4, 0x348),
    ('image_engine_state', 0xccbaa0, 0xb0), ('hdmi_state', 0xccc5d4, 0xac),
    ('movdc_state', 0x1625f40, 0x160), ('movdc_control', 0x1626068, 0x20),
    ('movdc_pools', 0x1626cd8, 0x3a0), ('display_completion', 0x162bc00, 0x240),
    ('display_staging', 0x17ad390, 0xf0), ('image_output_descriptor', 0x160e570, 0x20),
    ('sensor_mode', 0x173d308, 4), ('initcont_state', 0xca8494, 0x100),
    ('startup_machine_states', 0xca7ef8, 12), ('section_completions', 0xc61460, 0x40),
)
# Current event means the last selected event, not necessarily an event still
# pending in a queue. The decoded cell is data, not a prediction of execution.
FSM_SYSTEMS = {
    'ui': (0x1399e94, 0x139f974, 0x13a1070, 0x137a7a4, 4, 0x15e4ebc, 0x15fcc20),
    'rec': (0x13b57cc, 0x13b1010, 0x13b1e44, 0x13b1ad8, 2, 0x1624240, 0x16f6e18),
    'sys': (0x13d6648, 0x13d6c34, 0x13d6c6c, 0x13d680c, 2, 0x16fd1d4, 0x15da550),
}
FSM_PROBES = (('ui', 0, 'top-level UI'), ('ui', 24, 'REC initialization'),
              ('ui', 94, 'REC control dispatch'), ('ui', 25, 'REC movie'),
              ('ui', 151, 'PC live-view THROUGH request'),
              ('rec', 4, 'REC packet dispatch'), ('rec', 9, 'REC request'),
              ('rec', 16, 'REC movie'), ('sys', 0, 'SYS packet dispatch'))


def ram_range(address, count):
    physical = address - 0x40000000 if 0x40000000 <= address < 0x60000000 else address
    return count > 0 and 0 < physical and physical + count <= RAM_BYTES


class Reader:
    def __init__(self, board):
        self.board = board
        self.reads = []

    def raw(self, address, count, cpu=0):
        if not (ram_range(address, count) or 0xfff00000 <= address and address + count <= 0xfff01000):
            raise ValueError(f'Non-RAM diagnostic read refused: {address:#x}+{count:#x}')
        data = bytes(self.board.read_memory(address, count, cpu_id=cpu))
        if len(data) != count:
            raise ValueError('Truncated host diagnostic read')
        self.reads.append(dict(cpu=cpu, address=hex(address), bytes=count))
        return data

    def record(self, label, address, count, cpu=0):
        result = dict(label=label, address=hex(address), bytes=count, cpu=cpu)
        try:
            data = self.raw(address, count, cpu)
            result.update(hex=data.hex())
            if count % 4 == 0:
                result['words'] = [hex(v[0]) for v in struct.iter_unpack('<I', data)]
        except Exception as error:
            result['error'] = str(error)
        return result

    def value(self, address, count=4, cpu=0):
        return int.from_bytes(self.raw(address, count, cpu), 'little')


def fsm_state(reader, system, machine, label):
    chart_table, handlers_table, actions_table, counts, size, states, events = FSM_SYSTEMS[system]
    result = dict(system=system, machine=machine, label=label,
                  state_address=hex(states + machine * 2), event_address=hex(events + machine * 2))
    try:
        state = reader.value(states + machine * 2, 2)
        event = reader.value(events + machine * 2, 2)
        chart, handlers, actions = (reader.value(base + machine * 4)
                                   for base in (chart_table, handlers_table, actions_table))
        count = reader.value(counts + machine * 2, 2)
        result.update(state=state, last_selected_event=event, state_count=count,
                      chart=hex(chart), handlers=hex(handlers), actions=hex(actions))
        if not 0 < count <= 256 or state >= count or not chart or not handlers:
            raise ValueError('FSM is unloaded/unconfigured or the current state is outside the recovered table')
        # Both dispatchers mask their linear index to16 bits. Preserve that
        # operation, without following an arbitrary pointer outside RAM.
        cell = chart + ((event * count + state) & 0xffff) * size
        raw = reader.raw(cell, size)
        index, transition = struct.unpack('<Hh' if size == 4 else '<Bb', raw)
        result.update(cell_address=hex(cell), cell_hex=raw.hex(), handler_index=index,
                      selected_handler=hex(reader.value(handlers + index * 4)), transition=transition,
                      table_next_state=-transition if transition <= 0 else None)
        if transition > 0:
            result['selected_action'] = hex(reader.value(actions + transition * 4)) if actions else None
    except Exception as error:
        result['error'] = str(error)
    return result


def task_state(reader):
    tables, tasks = [], []
    for cpu, base in ((0, 0xfff00364), (1, 0xfff003e8)):
        table_record = reader.record('task_table_pointer_count', base, 8, cpu)
        tables.append(table_record)
        if 'hex' not in table_record:
            continue
        table, count = struct.unpack('<II', bytes.fromhex(table_record['hex']))
        if not 1 <= count <= 128 or not ram_range(table, count * 0x38):
            table_record['error'] = 'Candidate task-table count/range unvalidated; traversal refused'
            continue
        rows = reader.raw(table, count * 0x38, cpu)
        table_record.update(table=hex(table), count=count)
        for index in range(count):
            words = struct.unpack('<14I', rows[index * 0x38:(index + 1) * 0x38])
            item = dict(cpu=cpu, index=index, tcb_address=hex(table + index * 0x38),
                        tcb_words=[hex(v) for v in words], status_byte=words[3] & 0xff,
                        wait_object_candidate=hex(words[5]), saved_sp=hex(words[6]),
                        restore_entry=hex(words[7]))
            item['status_interpretation'] = {1: 'ready', 0x12: 'queue wait'}.get(
                words[3] & 0xff, 'unclassified')
            if ram_range(words[2], 0x28):
                descriptor = reader.record('task_descriptor', words[2], 0x28, cpu)
                item['descriptor'] = descriptor
                if 'hex' in descriptor:
                    desc = struct.unpack('<10I', bytes.fromhex(descriptor['hex']))
                    item.update(entry=hex(desc[2]), label=TASK_ENTRIES.get(desc[2]),
                                task_id=desc[8], active=bool(desc[9]), priority_candidate=desc[3],
                                stack_base=hex(desc[5]), stack_bytes=desc[4])
                    if item['label'] and ram_range(words[6], 0x100):
                        item['saved_stack'] = reader.record('saved_task_stack', words[6], 0x100, cpu)
            tasks.append(item)
    return tables, tasks


def collect(board):
    """Return bounded evidence from the current board, with no readiness shortcut."""
    reader = Reader(board)
    regions = {label: reader.record(label, address, count) for label, address, count in REGIONS}
    fsms = [fsm_state(reader, *probe) for probe in FSM_PROBES]
    tables, tasks = task_state(reader)
    def word(label, offset=0):
        item = regions[label]
        return int.from_bytes(bytes.fromhex(item['hex'])[offset:offset + 4], 'little') if 'hex' in item else None
    current, pending = word('ui_modes'), word('ui_modes', 12)
    top, rec_init = fsms[0], fsms[1]
    snapshot = copy.deepcopy(board.snapshot())
    devices = [copy.deepcopy(device.snapshot()) for device in board.devices if hasattr(device, 'snapshot')]
    scanout_state = getattr(board, 'scanout_state', None)
    scanout = scanout_state() if callable(scanout_state) else None
    result = dict(schema='x70-rec-state-v1', instructions=board.instructions,
                  virtual_ticks=board.virtual_ticks, failure=copy.deepcopy(board.failure),
                  cores=snapshot.get('cores'), milestones=snapshot.get('milestones'),
                  ui=dict(current_mode=current, current_mode_name=UI_MODES.get(current),
                          previous_mode=word('ui_modes', 4), pending_mode=pending,
                          last_mode_request_selector=word('ui_modes', 20), execution=word('ui_execution'),
                          top_level_state=top.get('state'), rec_init_state=rec_init.get('state'),
                          rec_init_busy=word('ui_rec_init_busy')),
                  recording=dict(task_entries=[t for t in tasks if t.get('label') == 'REC controller'],
                                 packet_command=None if word('rec_packet') is None else word('rec_packet') & 0xffff,
                                 movdc_state_word=word('movdc_state', 0x1c),
                                 display_slot=None if word('display_completion', 0x170) is None else word('display_completion', 0x170) & 0xffff),
                  display=dict(stream_mode=word('display_config', 0x1c),
                               lcd_selector=word('display_config', 0x10),
                               av_output_mode=word('display_config', 0x2c),
                               staged_source=word('display_staging', 0x6c),
                               source_shadow=word('image_shadows', 0x1e0),
                                   scanout=scanout),
                  observations=dict(mode3_applied_no_pending=current == 3 and pending == 0,
                                    top_level_rec_state=top.get('state') == 3,
                                    rec_init_machine_idle_candidate=rec_init.get('state') == 0,
                                    shooting_ready='unproved',
                                    handshake_history='A point snapshot does not prove initial SYS/REC completion history',
                                    responsive_real_input='unproved', changing_live_producer_frames='unproved'),
                  regions=regions, fsms=fsms, task_tables=tables, tasks=tasks, devices=devices,
                  memory_reads=reader.reads, limits=[
                      'Host RAM/SRAM reads and passive snapshots only; no guest instruction, MMIO transaction, callback, queue post or RAM assignment is supplied.',
                      'FSM tables are decoded at their current RAM addresses; unloaded/invalid tables are reported, not replaced by mapped firmware.',
                      'Last-selected events and packet buffers may be stale. Task/status/wait-object layouts are inferred from frozen stock kernel instructions; stack words are not a verified backtrace.',
                      'Mode3/top-level state3, an idle REC-init machine or a queue-waiting REC task alone do not establish shooting readiness.',
                      'Completed handshake history, sustained operational progress, stock rendered UI, responsive real input and changing producer frames require separate execution evidence.',
                  ])
    return result
