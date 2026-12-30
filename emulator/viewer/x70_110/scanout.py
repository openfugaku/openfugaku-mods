"""X70 1.10 compact scanout diagnostics."""
from __future__ import annotations

import copy


def _pick(obj, names):
    """Copy only existing, explicitly selected model fields."""
    return {name: copy.deepcopy(getattr(obj, name)) for name in names if hasattr(obj, name)}

def compact_board_state(board):
    """Read modeled registers/retained transactions, not stale MMIO RAM backing."""
    from emulator.viewer.x70_110.state import Reader, fsm_state
    from emulator.viewer.execution import summary
    from tools.emulator.prepare.core_devices import graphics_snapshot
    reader = Reader(board)
    ui = {'mode': reader.value(0xcbd3e0), 'pending': reader.value(0xcbd3ec),
          'busy': reader.value(0xcbf3a0),
          'rec_init': fsm_state(reader, 'ui', 24, 'REC initialization')}
    devices = [board.scanout_state(),dict(device='vector-gpu',**graphics_snapshot(board))]
    fields = {
        'JPEGDecodeControl': ('profile', 'resets', 'completed', 'operations'),
        'InputProcessingControl': ('event_profile', 'event_enable_generation', 'event_due',
                                  'event_source', 'event_irq', 'event_pending', 'event_arms',
                                  'event_assertions', 'event_acknowledgments', 'event_cancellations',
                                  'event_extra_attempts', 'event_stream_blocked', 'last_event'),
        'ProducerControl': ('data_profile', 'busy', 'dma_busy', 'dma_setup_step',
                            'dma_arm', 'pending_stop', 'last_stop'),
        'ImageWorkControl': ('data_profile', 'busy', 'dma_busy', 'pending_data', 'data_history'),
    }
    for device in board.devices:
        name = type(device).__name__
        if name in ('DisplayTiming', 'DisplayFormatter'):
            item = copy.deepcopy(device.snapshot())
            item.setdefault('device', name)
        elif name in fields:
            item = {'device': name, **_pick(device, fields[name])}
            if name == 'InputProcessingControl':
                item['recent_event_history'] = copy.deepcopy(device.event_history[-8:])
        else:
            continue
        devices.append(item)
    deadlines = []
    for device in board.devices:
        if hasattr(device, 'next_event_tick'):
            due = device.next_event_tick(board.virtual_ticks)
            if due is not None:
                deadlines.append({'device': type(device).__name__, 'tick': due})
    return {'instructions': board.instructions, 'virtual_ticks': board.virtual_ticks,
            'entry': board.entry, 'failure': copy.deepcopy(board.failure), 'quiescent': board.quiescent,
            'ui': ui, 'rec_initialization_idle': ui['mode'] == 3 and ui['pending'] == 0
                and ui['busy'] == 0 and ui['rec_init'].get('state') == 0
                and 'error' not in ui['rec_init'],
            'main_flags': hex(reader.value(0x162bddc)), 'devices': devices,
            'events': copy.deepcopy(board.event_log[-12:]), 'pending_deadlines': deadlines,
            **summary(board),
            'readiness_limits': 'Current idle flags do not establish handshake history or responsive shooting.'}


def _guest_boundary(board):
    """Cheap execution/IRQ boundary check; this is not a whole-DRAM fingerprint."""
    from emulator.testbed.display import guest_boundary
    return guest_boundary(board)
