#!/usr/bin/env python3
"""Stage physical shutter inputs on a saved native REC machine.

  PYTHONPATH=fujimod/bindings/python/python:. .venv/bin/python tools/drive_afs_shot.py \
    --snapshot .tools/portable-rec/rec-ready/paused --phase half:1000000 --interactive

Shutter stages change GPIO0/2 (S1) and GPIO0/3 (S2). Explicit feed actions arm
the selected external frame/statistics models. Stock scanning, debounce, AF,
capture and completion code run unchanged. No guest events, RAM patches or AF
results are supplied. A staged input or retained result word does not
establish autofocus or capture completion.
"""
from __future__ import annotations

import argparse
from collections import Counter, deque
import json
from pathlib import Path
import struct

ROOT = Path(__file__).resolve().parents[1]

MAX_RUN = 15_000_000
STAGES = {'released': (1, 1), 'half': (0, 1), 'full': (0, 0)}
KEYS = {'S1': (7, 0xb631a8, 2, 0x20), 'S2': (8, 0xb631c4, 3, 0x22)}
AF_KINDS = {0: 'MF', 1: 'AF-S wide', 2: 'AF-S single point',
            3: 'AF-S zone', 4: 'AF-S center', 5: 'AF-C wide',
            6: 'AF-C single point', 7: 'AF-C zone', 8: 'AF-C center'}


def count(text):
    value = int(text, 0)
    if not 0 <= value <= MAX_RUN:
        raise argparse.ArgumentTypeError('Instruction count must be 0..15000000')
    return value


def phase(text):
    try:
        name, budget = text.split(':')
        if name not in STAGES:
            raise ValueError('Unknown stage')
        return name, count(budget)
    except (ValueError, argparse.ArgumentTypeError) as error:
        raise argparse.ArgumentTypeError('Phase must be released|half|full:COUNT') from error


def console_summary(state):
    """Small CLI output; the reusable session retains full passive diagnostics."""
    capture = state['capture']
    result = {key: state[key] for key in ('instructions', 'ticks', 'failure', 'execution_error',
                                        'stage', 'keys', 'ui', 'scanner', 'af')}
    result['capture'] = {'media_status': capture['media_status'],
                         'frame_object': capture['frame_object'],
                         'acquisition': capture['acquisition'],
                         'rec_machines': [{key: item[key] for key in
                             ('machine', 'state', 'last_selected_event', 'selected_handler', 'error')
                             if key in item} for item in capture['rec_machines']]}
    if state['observed_counts']:
        result['observed_counts'] = state['observed_counts']
        result['recent_observations'] = state['recent_observations']
    if state['notifications'] and state['notifications']['counts']:
        result['notifications'] = state['notifications']
    if state.get('af_extraction'):
        result['af_extraction'] = state['af_extraction']
    for key in ('frame_source', 'af_statistics', 'measurement', 'contrast_af'):
        if state.get(key) is not None:
            result[key] = state[key]
    return result


class AfsShotSession:
    """Reusable staged driver; ordinary native-board continuations are bounded."""
    def __init__(self, board, *, observe=False):
        self.board = board
        from fujimod.remote import control
        from tools.raw_exposure.remote import board_remote, deliver_instruction_event, facts
        self._control = control('shutter_button')
        self.remote = board_remote(board, facts(),
            observer=lambda: deliver_instruction_event(board))
        self.execution_error = None
        self.counts, self.observed = Counter(), deque(maxlen=32)
        self.scanout = None
        self.notifications = None
        if observe:
            self._install_observer()

    def require_running(self):
        if self.board.failure is not None or self.execution_error is not None:
            raise ValueError('Restore a checkpoint before continuing after a strict stop')

    def set_stage(self, name):
        self.require_running()
        if name not in ('released', 'half', 'full'):
            raise ValueError('Unknown shutter stage')
        if name == 'released':
            self.remote.blocking.set_input(self._control, 'released', deadline=self.remote.now + 36_000_000)
        else:
            stage = 'half_press' if name == 'half' else 'full_press'
            self.remote.blocking.set_input(self._control, 'stage', stage=stage,
                                           deadline=self.remote.now + 36_000_000)
        return name

    def run(self, instructions):
        if type(instructions) is not int or not 0 <= instructions <= MAX_RUN:
            raise ValueError('Continuation must be 0..15000000 instructions')
        self.require_running()
        if instructions:
            try:
                self.board.run(instructions + 2 * self.board.quantum,
                               pause_after=self.board.instructions + instructions)
            except Exception as error:
                self.execution_error = {'type': type(error).__name__, 'error': str(error)}
        return self.summary()

    def step(self, stage, instructions):
        # Validate the budget before changing either external input.
        if type(instructions) is not int or not 0 <= instructions <= MAX_RUN:
            raise ValueError('Continuation must be 0..15000000 instructions')
        self.set_stage(stage)
        return self.run(instructions)

    def feed_af_frame(self):
        """Explicitly offer one future image/statistics input while S1 is held."""
        self.require_running()
        if self.remote.blocking.read(self._control).value.position != 'half_press':
            raise ValueError('Feed requires a debounced shutter half-press')
        state = self.summary()
        if not state['af']['afs_configured']:
            raise ValueError('Feed requires the selected stock AF-S instance')
        sources = [device for device in self.board.devices if type(device).__name__ == 'AfsFrameSource']
        producers = [device for device in self.board.devices if type(device).__name__ == 'ProducerControl']
        images = [device for device in self.board.devices if type(device).__name__ == 'ImageWorkControl']
        if len(sources) != 1 or len(producers) != 1 or len(images) != 1:
            raise ValueError('Feed requires one selected AF-S frame source, producer and image worker')
        from emulator import afs_statistics_frame
        from emulator import afs_frame_source
        previous = sources[0].request
        if previous is not None and previous.get('frame') == 9:
            return self._feed_contrast_af(sources[0], producers[0])
        measurement = previous is not None and previous.get('frame') == 6
        continuation = previous is not None and previous.get('frame') == 5
        pixels = previous is not None and previous.get('frame') == 7
        next_pixels = previous is not None and previous.get('frame') == 8
        if previous is not None and not (measurement or continuation or pixels or next_pixels):
            raise ValueError('No further sensor input is qualified for this request')
        # Select the named external lens law once for this shot scenario.
        # It follows the actual transmitted driver requests during later runs.
        lenses = [device for device in self.board.devices if type(device).__name__ == 'LensEndpoint']
        if len(lenses) == 1 and hasattr(lenses[0], 'enable_afs_motion'):
            from emulator.lens_af_motion import PROFILE as motion_profile
            if lenses[0].requests['focus'] is None:
                lenses[0].enable_afs_motion(motion_profile)
            elif (type(lenses[0].requests['focus']) is not dict
                  or lenses[0].requests['focus'].get('profile') != motion_profile):
                raise ValueError('Shot frame input requires the selected AF lens response law')
        if next_pixels:
            if previous.get('state') != 'acknowledged':
                raise ValueError('Next measurement frame requires the acknowledged previous input')
            from emulator import afs_measurement_data
            source_profile = getattr(afs_frame_source, 'MEASUREMENT_NEXT_FRAME_PROFILE', None)
            data_profile = getattr(afs_measurement_data, 'CONTINUATION_PROFILE', None)
            if (source_profile is None or data_profile is None
                    or not hasattr(sources[0], 'arm_next_measurement_frame')
                    or not hasattr(producers[0], 'arm_next_measurement_statistics')):
                raise ValueError('Selected emulator build does not support the next measurement frame')
            sources[0].arm_next_measurement_frame(source_profile)
        elif pixels:
            profile = getattr(afs_frame_source, 'MEASUREMENT_FRAME_PROFILE', None)
            if profile is None or not hasattr(producers[0], 'arm_measurement_statistics'):
                raise ValueError('Selected emulator build does not support measurement frame data')
            sources[0].arm_measurement_frame(profile)
        elif measurement:
            profile = getattr(afs_frame_source, 'MEASUREMENT_PROFILE', None)
            if profile is None or not hasattr(producers[0], 'arm_measurement'):
                raise ValueError('Selected emulator build does not support measurement input')
            sources[0].arm_measurement(profile)
        elif continuation:
            sources[0].arm_next(afs_frame_source.CONTINUATION_PROFILE)
        else:
            sources[0].arm()
        try:
            if next_pixels:
                producers[0].arm_next_measurement_statistics(data_profile)
            elif pixels:
                from emulator.afs_measurement_data import PROFILE
                producers[0].arm_measurement_statistics(PROFILE)
            elif measurement:
                producers[0].arm_measurement(
                    'declared-afs-generation4-measurement-producer-unmeasured')
            elif continuation:
                afs_statistics_frame.arm_next(producers[0], afs_statistics_frame.CONTINUATION_PROFILE)
                images[0].arm_afs_data(frame=6)
            else:
                afs_statistics_frame.arm(producers[0])
        except Exception as error:
            self.execution_error = {'type': type(error).__name__, 'error': str(error),
                                    'operation': 'feed-af-frame',
                                    'recovery': 'Restore checkpoint; source was armed before frame data failed'}
            raise ValueError('Restore checkpoint: source armed but frame data input failed') from error
        return self.summary()

    def _feed_contrast_af(self, source, producer):
        """Offer the separately selected AF owner, then one qualified clock."""
        if not hasattr(producer, 'arm_afs_focus'):
            raise ValueError('Selected emulator build does not support contrast AF initialization')
        if type(producer.rearm) is not dict:
            raise ValueError('Contrast AF requires the retained measurement owner')
        if 'afs_focus' not in producer.rearm:
            if (self.word(0x16223f8, 1) != 2
                    or self.word(0x1622490) != 1):
                raise ValueError('Contrast AF initialization awaits the stock state2 mode/lens request')
            # This explicit feed prepares hardware before the stock mode
            # prelude. Admission supplies no clock, pixels, IRQ or AF result.
            producer.arm_afs_focus()
            return self.summary()
        if not hasattr(source, 'af_admission'):
            raise ValueError('Selected emulator build does not support contrast AF clocks')
        admission = source.af_admission()
        if not admission['ready']:
            raise ValueError('Contrast AF input is not ready: ' + admission['reason'])
        from emulator import afs_contrast_clock as clocks
        if admission['kind'] == 'control':
            image = None
            if admission.get('control_phase') == 'initialize-source0':
                matches = [device for device in self.board.devices
                           if type(device).__name__ == 'ImageWorkControl']
                if len(matches) != 1 or not hasattr(matches[0], 'arm_afs_rearm'):
                    raise ValueError('Selected emulator build does not support contrast live-image rearm')
                image = matches[0]
            source.arm_af_control(clocks.CONTROL_PROFILE)
            if image is not None:
                try:
                    from emulator.image_work_devices import AFS_REARM_PROFILE
                    image.arm_afs_rearm(AFS_REARM_PROFILE)
                except Exception as error:
                    self.execution_error = {'type': type(error).__name__, 'error': str(error),
                        'operation': 'feed-contrast-af',
                        'recovery': 'Restore checkpoint; initialization clock was armed before image rearm failed'}
                    raise ValueError('Restore checkpoint: initialization clock armed but image rearm failed') from error
        elif admission['kind'] == 'pixel':
            if not hasattr(producer, 'arm_afs_focus_statistics'):
                raise ValueError('Selected emulator build does not support contrast AF data')
            from emulator import afs_focus_data
            previous_data = (producer.afs_focus_statistics_summary()
                             if hasattr(producer, 'afs_focus_statistics_summary') else None)
            data_arm, data_profile = producer.arm_afs_focus_statistics, afs_focus_data.PROFILE
            if previous_data is not None:
                if not hasattr(producer, 'arm_next_afs_focus_statistics'):
                    raise ValueError('Selected emulator build does not support subsequent contrast AF data')
                data_arm = producer.arm_next_afs_focus_statistics
                data_profile = afs_focus_data.CONTINUATION_PROFILE
            image = None
            if previous_data is None:
                matches = [device for device in self.board.devices
                           if type(device).__name__ == 'ImageWorkControl']
                if len(matches) != 1 or not hasattr(matches[0], 'arm_afs_preview_data'):
                    raise ValueError('Selected emulator build does not support the first AF preview image')
                image = matches[0]
            source.arm_af_pair(clocks.PIXEL_PROFILE)
            try:
                data_arm(data_profile)
                if image is not None:
                    from emulator.image_work_devices import AFS_PREVIEW_DATA_PROFILE
                    image.arm_afs_preview_data(AFS_PREVIEW_DATA_PROFILE)
            except Exception as error:
                self.execution_error = {'type': type(error).__name__, 'error': str(error),
                    'operation': 'feed-contrast-af',
                    'recovery': 'Restore checkpoint; pixel pair was armed before AF frame data failed'}
                raise ValueError('Restore checkpoint: pixel pair armed but AF frame data input failed') from error
        else:
            raise ValueError('Contrast AF input has an unknown clock kind')
        return self.summary()

    def frame_state(self):
        source = next((device for device in self.board.devices
                       if type(device).__name__ == 'AfsFrameSource'), None)
        producer = next((device for device in self.board.devices
                         if type(device).__name__ == 'ProducerControl'), None)
        source_state = None
        if source is not None:
            marker = source.request
            source_state = {'profile': source.profile, 'input_profile': marker.get('profile') if marker else None,
                            'ticks': source.ticks,
                            'state': marker['state'] if marker else 'unarmed',
                            'lifetimes': 1 + len(marker.get('history', [])) if marker else 0}
            if marker:
                source_state.update({key: marker[key] for key in ('generation', 'ordinal', 'attempt', 'frame',
                    'cpu', 'requested_tick', 'due_tick', 'asserted_tick', 'acknowledged_tick',
                    'canceled_tick', 'reason')})
                contract = marker.get('measurement')
                if contract is not None:
                    source_state['measurement'] = {key: contract[key] for key in
                        ('request_pointer', 'descriptor_pointer', 'descriptor_count')}
            if hasattr(source, 'af_summary'):
                source_state['contrast_scan'] = source.af_summary()
        statistics = None
        record = getattr(producer, 'rearm', None)
        data = record.get('afs_statistics') if type(record) is dict else None
        if data is not None:
            statistics = {key: data[key] for key in ('profile', 'state', 'armed_tick', 'source_epoch',
                'due_tick', 'completed_tick', 'ack_channel', 'ack_step', 'acknowledged_tick')}
            statistics['scene_sha256'] = data['latch']['scene']['payload_sha256']
            statistics['consumer_bytes'] = sum(span['bytes'] for span in data['latch']['plan'])
            statistics['lifetimes'] = 1 + len(record.get('afs_statistics_history', []))
        measurement = producer.measurement_summary() if producer is not None and hasattr(producer, 'measurement_summary') else None
        return source_state, statistics, measurement

    def summary(self):
        from emulator.x70_capture_state import collect
        board = self.board
        instances = []
        active = self.word(0xc5ebe0)
        frame_source, af_statistics, measurement = self.frame_state()
        for index in (0, 1):
            base = 0xc676b8 + index * 0x2458
            kind = self.word(base + 0x5a, 1)
            instances.append({'index': index, 'kind': kind, 'name': AF_KINDS.get(kind, 'unknown'),
                              'position': [self.word(base + 4), self.word(base + 8)],
                              'single_point_size': self.word(base + 0x3a, 2)})
        focus_mode = self.word(0xca6d44)
        producer = next((device for device in board.devices
                         if type(device).__name__ == 'ProducerControl'), None)
        contrast_af = None
        if producer is not None and hasattr(producer, 'afs_focus_summary'):
            contrast_af = producer.afs_focus_summary()
            if contrast_af is not None and hasattr(producer, 'afs_focus_statistics_summary'):
                contrast_af['statistics'] = producer.afs_focus_statistics_summary()
        from emulator.boards.profile import thaw
        return {'instructions': board.instructions, 'ticks': board.virtual_ticks,
                'failure': board.failure, 'execution_error': self.execution_error,
                'stage': self.remote.blocking.read(self._control).value.position, 'keys': self.key_records(),
                'ui': {'mode': self.word(0xcbd3e0), 'pending': self.word(0xcbd3ec),
                       'busy': self.word(0xcbf3a0),
                       'packet_key': self.word(0xcb05d8),
                       'packet_status': self.word(0xcb05e0, 2)},
                'scanner': {'callback': hex(self.word(0xca7d00)),
                            'period': self.word(0xca7cd8),
                            'shutter_gpio_edges': thaw(board.profile.board.get('gpio_irqs', ()))},
                'af': {'current_instance': active, 'instances': instances,
                       'focus_mode': focus_mode, 'focus_mode_name': AF_KINDS.get(focus_mode, 'unknown'),
                       'ae_af_lock': self.word(0xca6e10),
                       'afs_configured': (active in (0, 1) and 1 <= instances[active]['kind'] <= 4
                                          and 1 <= focus_mode <= 4),
                       'pdaf_result_count': self.word(0x162dbac, 1),
                       'pdaf_outcome': self.word(0x162dff4),
                       's1_result_header': self.raw(0x162fd48, 8).hex()},
                'observed_counts': dict(self.counts), 'recent_observations': list(self.observed),
                'capture': collect(board),
                'notifications': self.notifications.summary() if self.notifications else None,
                'af_extraction': next((device.snapshot() for device in board.devices
                                       if type(device).__name__ == 'AFExtractionControl'), None),
                'frame_source': frame_source, 'af_statistics': af_statistics, 'measurement': measurement,
                'contrast_af': contrast_af,
                'limits': 'Declared external pin levels and virtual instruction budgets; '
                          'retained words alone do not establish AF/capture completion or physical timing.'}

    def raw(self, address, size):
        return bytes(self.board.read_memory(address, size, cpu_id=0))

    def key_records(self):
        result = {}
        for name, (identifier, address, pin, tag) in KEYS.items():
            data = self.raw(address, 28)
            if (len(data) != 28 or struct.unpack_from('<I', data)[0] != identifier
                    or data[9] != 4 or struct.unpack_from('<I', data, 12)[0] != pin
                    or struct.unpack_from('<H', data, 18)[0] != tag):
                raise ValueError('Stock ' + name + ' key record is unloaded or incompatible')
            result[name] = {'id': identifier, 'record': hex(address), 'port': 0, 'pin': pin,
                            'active_level': 0, 'debounce_scans': data[20], 'stable': data[21],
                            'sample': data[22], 'previous': data[23], 'consecutive': data[24]}
        return result

    def word(self, address, size=4):
        data = self.raw(address, size)
        if len(data) != size:
            raise ValueError('Truncated stock state read')
        return int.from_bytes(data, 'little')

    def sample(self, output):
        from emulator.viewer.scanout_session import WarmScanoutSession
        from tools.continue_rec_scanout import console_summary
        if self.scanout is None:
            from emulator.viewer_support import for_firmware
            self.scanout = WarmScanoutSession(self.board, output,
                                              viewer=for_firmware('x70-110'))
        return console_summary(self.scanout.sample())

    def _install_observer(self):
        from emulator.viewer.ram_observation import RamObservation,dispatch_observer
        from fujimod.emulator.registers import R0
        from emulator.x70_capture_state import CaptureNotifications
        self.notifications=CaptureNotifications(self.board,max_events=32)
        board=self.board
        ranges=((0xb631a8,0xb631e0),(0xc9b23c,0xc9b391),(0xb650f0,0xb650f4),
                (0xcb05d8,0xcb05e4),(0x162dbac,0x162dbad),(0x162dff4,0x162dff8),(0x162fd48,0x162fd50))
        def event(instructions,pc,name,value):
            self.counts[name]+=1
            self.observed.append(dict(instruction=instructions,pc=hex(pc),event=name,value=value))
        def consume(row):
            if row['source']!='cpu-write':return
            physical,pc,value=row['physical'],row['pc']&~0x40000000,row['value']
            before=int.from_bytes(bytes(row['before']),'little')
            if value==before:return
            name=None
            if pc==0x93fd38 and 0xc9b23c<=physical<=0xc9b390 and value in (7,8,0x87,0x88):name='key_queue'
            elif physical in (0xb631bd,0xb631d9):name='S1_stable' if physical==0xb631bd else 'S2_stable'
            elif physical==0xcb05d8 and value in (7,8):name='UI_key'
            elif physical in (0x162dbac,0x162dff4,0x162fd48,0x162fd4c):
                name={0x162dbac:'pdaf_result_count',0x162dff4:'pdaf_outcome',0x162fd48:'s1_result_header',0x162fd4c:'s1_result_tail'}[physical]
            if name:event(row['instructions'],row['pc'],name,value)
        self.ram_observation=RamObservation(board,ranges,consume)
        def dispatch(cpu,core,pc):
            self.notifications.observe_dispatch(cpu,core)
            identifier=int.from_bytes(cpu.mem_read(cpu.reg_read(R0),4),'little')
            if identifier in (7,8,0x87,0x88):event(board.instructions,pc,'key_dispatch',identifier)
        dispatch_observer(board,dispatch)
