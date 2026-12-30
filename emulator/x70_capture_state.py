"""Bounded, read-only stock S1/S2 and acquisition diagnostics.

The frozen X70 1.10 corpus establishes the addresses and bit helpers below.
These retained values are useful between execution slices; they do not record
chronology or prove a newly acquired image. No MMIO endpoint, guest callback,
queue, firmware instruction or RAM assignment is supplied by this module.
"""
from __future__ import annotations

import struct
from collections import Counter, deque

from .viewer.x70_110.state import Reader, fsm_state, ram_range


NOTIFICATION_ENTRY = 0x1138890
NOTIFICATION_NAMES = {
    0x823: 'WRITING', 0x824: 'WRITING_COMPLETE',
    0x828: 'S1_AF_FOCALIZE', 0x829: 'S1_COMPLETE', 0x82b: 'EXPOSURE_DONE',
    0x83a: 'REC_DISP_START', 0x83b: 'REC_DISP_STOP',
    0x83c: 'S2_COUNT_START', 0x83d: 'S2_SHADE_START', 0x83e: 'S2_COMPLETE',
}
FRAME_OBJECT_POINTER = 0x15fcdfc
# record_route_memory_message identity/token fields and its action bitset;
# S2 count and shade both set action bit 4 (see FRAME_ACTIONS).
FRAME_OBJECT = dict(frame_pointer=FRAME_OBJECT_POINTER, identifier=4, token=0x10, actions=0x3c, started=4, completed=6)
# 115BA7C records these actions after the real notification dispatch. Count
# and shade share bit4. The bit helpers 11CEE94/11CEF30 use bit>>5 word lanes.
FRAME_ACTIONS = {3: 'REC_DISP_START', 4: 'S2_COUNT_OR_SHADE_START', 6: 'S2_COMPLETE'}


class CaptureNotifications:
    """Observe actual stock notification packets at an existing RAM hook.

    The caller's optional B650F0 read hook must call ``observe_dispatch`` only
    at PC9C9478. No hook is installed here, and the object stays outside the
    modeled board. Observation may disable portable checkpoint eligibility;
    use a separate branch when instruction dispatch chronology is needed.
    """
    def __init__(self, board, *, max_events=128):
        if type(max_events) is not int or not 1 <= max_events <= 512:
            raise ValueError('Capture notification event bound must be 1..512')
        self.board = board
        self.events = deque(maxlen=max_events)
        self.counts = Counter()

    def observe_dispatch(self, cpu, core):
        from fujimod.emulator.registers import LR as UC_ARM_REG_LR, PC as UC_ARM_REG_PC, R0 as UC_ARM_REG_R0
        if (cpu.reg_read(UC_ARM_REG_PC) != 0x9c9478
                or cpu.reg_read(UC_ARM_REG_LR) != 0x11388e8):
            return False
        pointer = cpu.reg_read(UC_ARM_REG_R0)
        if pointer & 3 or not ram_range(pointer, 8):
            raise ValueError('Stock notification packet is outside aligned modeled RAM')
        raw = bytes(self.board.read_memory(pointer, 8, cpu_id=core))
        if len(raw) != 8:
            raise ValueError('Truncated stock notification packet')
        event, token = struct.unpack('<2I', raw)
        if event not in NOTIFICATION_NAMES:
            return False
        self.counts[event] += 1
        self.events.append({'instructions': self.board.instructions,
                            'virtual_ticks': self.board.virtual_ticks, 'cpu': core,
                            'event': event, 'name': NOTIFICATION_NAMES[event], 'token': token})
        return True

    def summary(self):
        return {'counts': {NOTIFICATION_NAMES[event]: count for event, count in self.counts.items()},
                'events': [dict(event) for event in self.events],
                'limit': 'Actual notification dispatch in the observed branch. S2_COMPLETE alone does not establish a new image.'}


def collect(board):
    """Read a compact point snapshot without converting markers to success."""
    reader = Reader(board)

    def value(address, count=4):
        return reader.value(address, count)

    object_pointer = value(FRAME_OBJECT_POINTER)
    frame = {'pointer': object_pointer, 'present': bool(object_pointer)}
    if object_pointer:
        if object_pointer & 3 or not ram_range(object_pointer, 0x80):
            frame['error'] = 'Current frame-object pointer is outside aligned modeled RAM'
        else:
            raw = reader.raw(object_pointer, 0x80)
            word = lambda offset: struct.unpack_from('<I', raw, offset)[0]
            actions = [word(0x3c + index * 4) for index in range(3)]
            frame.update(kind=word(0), identifier=word(4), token=word(0x10),
                         related_token=word(0x18), action_words=actions,
                         action_markers={label: bool(actions[bit >> 5] & (1 << (bit & 31)))
                                         for bit, label in FRAME_ACTIONS.items()},
                         status_word_54=word(0x54), status_word_6c=word(0x6c),
                         status_word_78=word(0x78))

    from tools.emulator.prepare.card import CardFiles
    devices = {'sd': CardFiles.for_board(board).state()} if 'sd-host' in getattr(board,'native_storage_nodes',{}) else {}
    for device in board.devices:
        if type(device).__name__ == 'ImageWorkControl':
            devices['image_output'] = {'profile': device.data_profile,
                                      'pending': device.pending_data is not None,
                                      'completed_jobs': len(device.data_history),
                                      'recent_outputs': [dict(output)
                                          for job in device.data_history[-2:]
                                          for output in job.get('outputs', ())]}

    packet = struct.unpack('<4I', reader.raw(0x15da570, 16))
    ui_packet = struct.unpack('<2I', reader.raw(0xcb05d8, 8))
    return {
        'schema': 'x70-capture-state-v1', 'instructions': board.instructions,
        'virtual_ticks': board.virtual_ticks, 'failure': board.failure,
        'ui_mode': value(0xcbd3e0),
        'last_ui_notification': {'event': ui_packet[0], 'token': ui_packet[1],
                                 'name': NOTIFICATION_NAMES.get(ui_packet[0])},
        'last_rec_packet': {'command': packet[0] & 0xffff, 'words': list(packet)},
        'media_status': value(0xcca2ec), 'media_gate_word_cc2188': value(0xcc2188),
        'frame_object': frame,
        'rec_machines': [fsm_state(reader, 'rec', machine, label) for machine, label in
                         ((20, 'S2 control'), (21, 'S1 completion'),
                          (27, 'S1 operation request'), (30, 'S1/S2 continuation'),
                          (51, 'record status'))],
        # 1110E38 reads these two getters before op32; 121942C sends the
        # packed 3C-byte request to queue2B/command3B06. Only retained state
        # is reported here; presence of a request is not evidence it ran.
        's1_preflight': {'gate_cc49fc': value(0xcc49fc),
                         'gate_cc4a18': value(0xcc4a18),
                         'operation_17d7178': value(0x17d7178),
                         'operation_frame_17d7188': value(0x17d7188),
                         'operation_status_17d7190': value(0x17d7190),
                         'continuation_operation_1624568': value(0x1624568),
                         'request_callback': value(0x15ea898),
                         'request_mode': value(0x15ea89c),
                         'request_flags': value(0x15ea8a8),
                         'record_machine0_state': value(0x15f87f0, 2),
                         'record_machine3_state': value(0x15f87f6, 2),
                         'record_machine11_state': value(0x15f8806, 2)},
        'acquisition': {'state': value(0x15f68a4), 'callback': value(0x15f68a8),
                        'current_statistics_buffer': value(0x15f6bf8),
                        'applied_sensor_mode': value(0x173d308)},
        'measurement_slots': {'state': value(0x15d4688), 'active': value(0x15d468c),
                              'phase': value(0x15d476c), 'control_index': value(0x15d4770, 1),
                              'acquisition_index': value(0x15d4771, 1),
                              'completed_count': value(0x15d4772, 1),
                              'requested_count': value(0x15d4880)},
        # Lower20 selects the phase/contrast child after lower21 metering.
        # CCDE64 is a signed logical estimate, not a measured motor position.
        'focus_pipeline': {'branch_selector': value(0x15d7780),
                           'machine20_state': value(0x15f8818, 2),
                           'machine21_state': value(0x15f881a, 2),
                           'machine27_state': value(0x15f8826, 2),
                           'machine28_state': value(0x15f8828, 2),
                           'logical_focus_position': int.from_bytes(reader.raw(0xccde64, 2),
                                                                    'little', signed=True)},
        'readiness': {'drain_state': value(0x15f6e48),
                      'drain_remaining': value(0x15f6e4c, 1),
                      'drain_flags': value(0x15f8446, 1),
                      'imgdc_outer_state': value(0x15e32d0),
                      'imgdc_inner_state': value(0x17b4fec),
                      'raw_state': value(0x15e692c),
                      'raw_requested': value(0x15be911, 1),
                      'measurement_client_state': value(0x15f880a, 2),
                      'measurement_control_state': value(0x15f8808, 2),
                      'lower_machine5_state': value(0x15f87fa, 2),
                      'lower_machine7_state': value(0x15f87fe, 2),
                      'shutter_request_flags': value(0x17cb844)},
        'devices': devices,
        'limits': [
            'Packet/event/action values are retained point observations; they do not prove chronological dispatch or completion of this shot.',
            'S2_COMPLETE also occurs in cleanup paths. A new image requires an observed exposure/readout transaction and a validated output buffer.',
            'Acquisition state and its small statistics buffer refer to IMGDC producer data; they are not a full-resolution photo or JPEG.',
            'SD writes and dirty sectors are media activity; a newly created image file requires separate stock filesystem and JPEG validation.',
        ],
    }
