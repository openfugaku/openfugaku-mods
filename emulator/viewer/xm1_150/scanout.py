"""X-M1 1.50 compact scanout diagnostics."""
from __future__ import annotations

import copy
from dataclasses import asdict


def _pick(obj, names):
    """Copy only existing, explicitly selected model fields."""
    return {name: copy.deepcopy(getattr(obj, name)) for name in names if hasattr(obj, name)}

def compact_board_state(board):
    """Read modeled registers/retained transactions, not stale MMIO RAM backing."""
    from emulator.viewer.xm1_150.state import Reader, ui_state
    from emulator.viewer.execution import summary
    from tools.emulator.prepare.core_devices import graphics_snapshot
    from emulator.producer_stream import StatisticsFrame
    ui = ui_state(Reader(board))
    devices = [board.scanout_state(),dict(device='vector-gpu',**graphics_snapshot(board))]
    fields = {
        'InputProcessingControl': ('event_profile', 'event_enable_generation', 'event_due',
                                  'event_source', 'event_irq', 'event_pending', 'event_arms',
                                  'event_assertions', 'event_acknowledgments', 'event_cancellations',
                                  'event_extra_attempts', 'event_stream_blocked', 'last_event',
                                  'registers', 'command_profile', 'command_armed',
                                  'pending_command', 'last_command', 'last_rejected',
                                  'phase_clock_due'),
        'ProducerControl': ('data_profile', 'busy', 'dma_busy', 'dma_setup_step',
                            'dma_arm', 'pending_stop', 'last_stop', 'stream'),
        'ImageWorkControl': ('data_profile', 'busy', 'dma_busy', 'pending_data', 'data_history', 'stream'),
    }
    for device in board.devices:
        name = type(device).__name__
        if name in ('DisplayTiming', 'DisplayFormatter'):
            item = copy.deepcopy(device.snapshot())
            item.setdefault('device', name)
        elif name in fields:
            item = {'device': name, **_pick(device, fields[name])}
            if name == 'InputProcessingControl':
                item['phase_clock_pending'] = {int(source): asdict(edge)
                                               for source, edge in device.phase_clock_pending.items()}
                item['recent_event_history'] = copy.deepcopy(device.event_history[-8:])
            if name == 'ProducerControl' and item.get('stream') is not None:
                frame = item['stream'].get('frame')
                if type(frame) is StatisticsFrame:
                    item['stream']['frame'] = asdict(frame)
        elif name == 'BootInputs':
            item = dict(device=name, input_levels=dict(device.gpio_inputs))
        elif name in ('PulseOutputs', 'SerialAudioControlRegisters', 'SerialAudioTransmitSink', 'FujiDecompressor', 'LoaderMemoryDMA', 'InputAuxiliaryControl'):
            item = {'device': name, 'state': device.snapshot()}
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
            'ui': ui, 'rec_initialization_idle': None, 'devices': devices,
            'events': copy.deepcopy(board.event_log[-12:]), 'pending_deadlines': deadlines,
            **summary(board),
            'readiness_limits': 'Current idle flags do not establish handshake history or responsive shooting.'}
