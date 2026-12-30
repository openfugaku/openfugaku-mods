"""Bounded passive trace for the checked X-E2S stock capture-start path."""
from fujimod.emulator import registers


MAX_SAMPLES = 8
MAX_HITS = 0x7fffffff
PROBES = (
    # Function entry records the direct callback caller in LR.
    ('start_entry', 0x01185354, 0xe92d4df0),
    ('conversion_call', 0x0118549c, 0xeb002240),
    ('conversion_result', 0x011854a8, 0xe5830018),
    ('allocation_call', 0x0118dde8, 0xeb000225),
    ('allocation_result', 0x0118ddec, 0xe2505000),
    # Status 3 for component 0x47 is published before the generic vector call.
    ('status47_publish', 0x01120180, 0xebffe1f1),
    ('component_dispatch', 0x011189d0, 0xe12fff33),
)

# These instructions establish the state-to-status branch and the generic
# status/stride/phase row calculation observed at the two probe sites.
CODE_CHECKS = (
    (0x011200e0, 0xe30130d8),  # movw state address, #0x10d8
    (0x011200e4, 0xe3403163),  # movt state address, #0x163
    (0x011200e8, 0xe5933000),  # load current memory operation state
    (0x01120164, 0xe3530003),  # compare state with 3
    (0x01120168, 0x1a000009),  # leave status-3 case when unequal
    (0x01120174, 0xe3a02003),  # status value 3
    (0x01120178, 0xe1c328be),  # store component-0x47 status
    (0x0112017c, 0xe3a00047),  # component selector 0x47
    (0x0111897c, 0xe30a2098),  # status table base low half
    (0x01118980, 0xe3402172),  # status table base high half
    (0x01118984, 0xe1a03084),  # selector * 2
    (0x01118988, 0xe19250b3),  # load component status
    (0x0111898c, 0xe3002bac),  # stride table base low half
    (0x01118990, 0xe340213e),  # stride table base high half
    (0x01118994, 0xe192c0b3),  # load component stride
    (0x01118998, 0xe3072490),  # phase table base low half
    (0x0111899c, 0xe3402165),  # phase table base high half
    (0x011189a0, 0xe19220b3),  # load runtime phase
    (0x011189b0, 0xe0232c95),  # status * stride + phase
    (0x011189b4, 0xe6ff3073),  # narrow row index to 16 bits
    (0x011189bc, 0xe7d13083),  # load event selector byte
    (0x011189c0, 0xe7903103),  # load selected callback pointer
)

DATA_CHECKS = (
    ('component_47_callback_vector', 0x013e0200, bytes.fromhex('20593e01')),
    ('component_47_event_map', 0x013e49c0, bytes.fromhex('e45b3e01')),
    ('component_47_stride', 0x013e0c3a, bytes.fromhex('0500')),
    ('status_3_phase_0_event', 0x013e5c02, bytes.fromhex('0801')),
    ('component_47_init_callback', 0x013e5940, bytes.fromhex('1cbd1401')),
)

COMMAND_ADDRESS = 0x0160ac40
OPERATION_STATE_ADDRESS = 0x016310d8
STATUS_ADDRESS = 0x0172a126
PHASE_ADDRESS = 0x0165751e


class CaptureStartDiagnostic:
    """Observe dispatch and allocation outcomes only during one shutter attempt.

    Probe words are checked against the selected running image before adding
    points to the camera's existing native-menu observer. The trace never
    changes registers or guest memory and retains only bounded scalar samples.
    """
    def __init__(self, camera):
        self.camera = camera
        self.board = camera.board
        self.state = 'unarmed'
        self.reason = None
        self.counts = {role: 0 for role, _, _ in PROBES}
        self.callers = []
        self.allocation_results = []
        self.conversion_results = []
        self.status_publications = []
        self.callback_selections = []
        self.read_errors = []
        self.verified_dispatch_data = []
        self._callbacks = {}
        self._original_presence = {}
        self._armed = False

    def _hit(self, role, cpu):
        self.counts[role] = min(self.counts[role] + 1, MAX_HITS)
        if role == 'start_entry':
            self.callers.append(cpu.reg_read(registers.LR))
            del self.callers[:-MAX_SAMPLES]
        elif role == 'allocation_result':
            self.allocation_results.append(cpu.reg_read(registers.R0) != 0)
            del self.allocation_results[:-MAX_SAMPLES]
        elif role == 'conversion_result':
            self.conversion_results.append(cpu.reg_read(registers.R0) != 0)
            del self.conversion_results[:-MAX_SAMPLES]
        elif role == 'status47_publish':
            self.status_publications.append(self._dispatch_state(cpu, include_callback=False))
            del self.status_publications[:-MAX_SAMPLES]
        elif role == 'component_dispatch':
            if cpu.reg_read(registers.R4) == 0x47:
                self.callback_selections.append(self._dispatch_state(cpu, include_callback=True))
                del self.callback_selections[:-MAX_SAMPLES]

    def _read_value(self, role, name, address, size):
        try:
            return int.from_bytes(self.board.read_memory(address, size, 0), 'little')
        except Exception as exc:
            self.read_errors.append(dict(role=role, field=name, error=type(exc).__name__))
            del self.read_errors[:-MAX_SAMPLES]
            return None

    @staticmethod
    def _hex_or_none(value):
        return None if value is None else hex(value)

    def _dispatch_state(self, cpu, *, include_callback):
        role = 'component_dispatch' if include_callback else 'status47_publish'
        result = dict(
            component=self._hex_or_none(cpu.reg_read(registers.R4 if include_callback else registers.R0)),
            command=self._hex_or_none(self._read_value(role, 'command', COMMAND_ADDRESS, 2)),
            operation_state=self._hex_or_none(self._read_value(role, 'operation_state', OPERATION_STATE_ADDRESS, 4)),
            status=self._hex_or_none(self._read_value(role, 'status', STATUS_ADDRESS, 2)),
            phase=self._hex_or_none(self._read_value(role, 'phase', PHASE_ADDRESS, 2)),
        )
        if include_callback:
            result['callback'] = self._hex_or_none(cpu.reg_read(registers.R3))
        return result

    def arm(self):
        if self.state != 'unarmed':
            raise RuntimeError('Capture-start diagnostic can be armed only once')
        if self.camera.catalog.firmware_id != 'xe2s-111':
            self.state, self.reason = 'unavailable', 'selected firmware is not X-E2S 1.11'
            return self
        if self.board.instruction_observer != self.camera._breakpoint:
            self.state, self.reason = 'unavailable', 'native-menu instruction observer is not owned'
            return self
        probes = getattr(self.camera, '_probes', None)
        if not isinstance(probes, dict):
            self.state, self.reason = 'unavailable', 'native-menu probe map is unavailable'
            return self
        for address, expected in CODE_CHECKS:
            try:
                actual = int.from_bytes(self.board.read_memory(address, 4, 0), 'little')
            except Exception as exc:
                self.state = 'unavailable'
                self.reason = f'dispatch instruction could not be read at {address:#x}: {type(exc).__name__}'
                return self
            if actual != expected:
                self.state, self.reason = 'unavailable', f'dispatch instruction differs at {address:#x}'
                return self

        for _, address, expected in PROBES:
            try:
                actual = int.from_bytes(self.board.read_memory(address, 4, 0), 'little')
            except Exception as exc:
                self.state = 'unavailable'
                self.reason = f'probe instruction could not be read at {address:#x}: {type(exc).__name__}'
                return self
            if actual != expected:
                self.state, self.reason = 'unavailable', f'probe instruction differs at {address:#x}'
                return self

        for name, address, expected in DATA_CHECKS:
            try:
                actual = self.board.read_memory(address, len(expected), 0)
            except Exception as exc:
                self.state = 'unavailable'
                self.reason = f'dispatch data could not be read at {address:#x}: {type(exc).__name__}'
                return self
            if actual != expected:
                self.state, self.reason = 'unavailable', f'dispatch data differs at {address:#x}'
                return self
            self.verified_dispatch_data.append(dict(name=name, address=hex(address), bytes=actual.hex()))

        for role, address, _ in PROBES:
            callback = lambda cpu, role=role: self._hit(role, cpu)
            self._callbacks[address] = callback
            self._original_presence[address] = address in probes
            callbacks = probes.setdefault(address, [])
            callbacks.append(callback)
        try:
            for core in (0, 1):
                self.board._native.instruction_points(core, sorted(probes))
        except Exception as exc:
            cleanup_errors = self._cleanup()
            reason = f'instruction points could not be armed: {type(exc).__name__}'
            if cleanup_errors:
                reason += '; cleanup failed: ' + ', '.join(cleanup_errors)
            self.state, self.reason = 'unavailable', reason
            return self
        self._armed = True
        self.state = 'armed'
        return self

    def _remove_callbacks(self):
        probes = getattr(self.camera, '_probes', {})
        for address, callback in self._callbacks.items():
            callbacks = probes.get(address)
            if callbacks is None:
                continue
            callbacks[:] = [row for row in callbacks if row is not callback]
            if not probes[address] and not self._original_presence.get(address, False):
                del probes[address]

    def _restore_points(self):
        if self.board.instruction_observer == self.camera._breakpoint:
            points = sorted(self.camera._probes)
            errors = []
            for core in (0, 1):
                try:
                    self.board._native.instruction_points(core, points)
                except Exception as exc:
                    errors.append(exc)
            if errors:
                raise RuntimeError('one or more core probe sets could not be restored') from errors[0]

    def _cleanup(self):
        errors = []
        for operation in (self._remove_callbacks, self._restore_points):
            try:
                operation()
            except Exception as exc:
                errors.append(type(exc).__name__)
        return errors

    def close(self):
        if not self._armed:
            return
        errors = self._cleanup()
        self._armed = False
        if errors:
            self.state = 'unavailable'
            self.reason = 'diagnostic cleanup failed: ' + ', '.join(errors)
        else:
            self.state = 'closed'

    def _classification(self):
        if self.state != 'armed':
            return 'trace_unavailable'
        if not self.counts['start_entry']:
            return 'start_callback_not_observed'
        if not self.counts['conversion_call']:
            return 'start_callback_entered_conversion_not_observed'
        if self.allocation_results and not self.allocation_results[-1]:
            return 'conversion_allocation_returned_null'
        if self.counts['allocation_call'] and not self.allocation_results:
            return 'conversion_allocation_did_not_return'
        if not self.counts['allocation_call']:
            return 'conversion_entered_allocation_not_observed'
        if self.conversion_results and not self.conversion_results[-1]:
            return 'conversion_returned_null_after_allocation'
        if self.conversion_results:
            return 'conversion_returned_object'
        return 'conversion_result_not_observed'

    def snapshot(self):
        return dict(state=self.state, reason=self.reason,
            counts=dict(self.counts), callers=[hex(value) for value in self.callers],
            allocation_results=list(self.allocation_results),
            conversion_results=list(self.conversion_results),
            status_publications=list(self.status_publications),
            callback_selections=list(self.callback_selections),
            read_errors=list(self.read_errors),
            verified_dispatch_data=list(self.verified_dispatch_data),
            classification=self._classification())
