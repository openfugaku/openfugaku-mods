"""Cooperative USB bus operations over a selected controller and stock RustBoard.

Each operation yields after one passive publication or store stop and returns its real
result through StopIteration.value. The caller owns scheduling and cancellation.

No libusb handle or service command decoder. Only standard USB enumeration
is interpreted; vendor control and bulk payloads are opaque transport bytes.
"""
import json
import struct


class NativeUSBEndpoint:
    """Host-side view of an endpoint owned by the native board."""

    def __init__(self, board, contract, *, node='usb'):
        from fujimod.emulator.usb import EndpointPort
        self.board, self.contract, self.node = board, contract, node
        self.port = EndpointPort(board.native, node)
        self._snapshot = None
        self._rx_packets = [b'', b'']
        self.refresh()

    def refresh(self):
        status = self.port.status()
        if not isinstance(status, dict) or not isinstance(status.get('endpoint'), dict):
            raise RuntimeError('Native USB endpoint state is unavailable')
        self.connected = status.get('connected') is True
        self._snapshot = status['endpoint']
        return self._snapshot

    @property
    def options(self):
        return self._snapshot['options']

    @property
    def regs(self):
        return {offset * 4: value for offset, value in enumerate(self._snapshot['registers'])}

    @property
    def setup_position(self):
        return self._snapshot['setup_position']

    @property
    def rx_positions(self):
        return self._snapshot['rx_position']

    @property
    def rx(self):
        return self._rx_packets

    @property
    def tx(self):
        return [[None] * count for count in self._snapshot['tx_packets']]

    def host_reset(self):
        self.port.reset()
        self._rx_packets = [b'', b'']

    def host_setup(self, packet):
        self.port.setup(packet)

    def host_out(self, endpoint, packet):
        channel = dict(self.contract.out_endpoints).get(endpoint)
        if channel is None:
            raise ValueError('Unadmitted USB OUT endpoint')
        self._rx_packets[channel] = packet
        self.port.out(endpoint, packet)

    def host_in(self, endpoint, size):
        return self.port.in_packet(endpoint, size)

    def host_in_token(self, endpoint):
        self.port.in_token(endpoint)

    def _route(self, line):
        if line != self.contract.irq:
            raise ValueError('USB host requested an unadmitted interrupt route')
        return self._snapshot['wiring']['irq']['Core']['core']

    def irq_retired(self, line):
        owner = self._route(line)
        states = json.loads(self.board.native.device_states('exr2-interrupt-controller'))
        if not 0 <= owner < len(states):
            raise RuntimeError('USB interrupt owner is absent from the native board')
        registers = states[owner]['registers']
        pending = registers['pending'][line // 32] & (1 << (line % 32))
        active = registers['active']
        return not pending and not any(
            item == line or isinstance(item, dict) and item.get('line') == line
            for item in active)


class USBHostBus:
    def __init__(self, board, control, *, ticks_per_ms=4000, instructions_per_ms=1000, quantum=10000,
                 progress_check=None):
        if control._endpoint is None or not control.power.usb_connected:
            raise ValueError('Virtual USB host requires a selected connected endpoint model')
        if any(type(v) is not int or v <= 0 for v in (ticks_per_ms, instructions_per_ms, quantum)):
            raise ValueError('Virtual USB host scheduling bounds must be positive')
        if progress_check is not None and not callable(progress_check):
            raise ValueError('Virtual host progress check must be callable')
        self.board, self.control, self.endpoint = board, control, control._endpoint
        self.ticks_per_ms, self.instructions_per_ms, self.quantum = ticks_per_ms, instructions_per_ms, quantum
        self.progress_check = progress_check
        self.claimed = False
        self.enumeration = None
        self.operations = []
        self.last_wait = None

    def _pump(self, predicate, *, timeout_ms, label):
        if type(timeout_ms) is not int or timeout_ms <= 0:
            raise ValueError('Virtual transfer timeout must be positive')
        self.last_wait = label
        deadline = self.board.virtual_ticks + timeout_ms * self.ticks_per_ms
        if self.progress_check is not None:
            self.progress_check()
        from fujimod.emulator.waits import wait_steps
        def observed():
            # Passive checks can read guest publication state. Include those
            # reads in the wait dependency set so a short-lived completion
            # cannot run entirely between host transport slices.
            if self.progress_check is not None:
                self.progress_check()
            # Endpoint properties are transport views of this native owner.
            # Include IRQ retirement because it can outlast endpoint ACK.
            refresh = getattr(self.endpoint, 'refresh', None)
            if refresh is not None:
                refresh()
            else:
                self.board.native.device_states('usb-controller')
                self.board.native.device_states('exr2-interrupt-controller')
            return predicate()
        def progress():
            if self.board.failure:
                raise RuntimeError(f'{label}: stock execution failed: {self.board.failure}')
            if self.progress_check is not None:
                self.progress_check()
        try:
            yield from wait_steps(self.board, observed, label,
                instruction_limit=timeout_ms * self.instructions_per_ms, deadline=deadline,
                max_run_instructions=self.quantum,
                # USB's complete snapshot includes its entire DMA scratch
                # allocation. Comparing it around every FIFO register access
                # is much more expensive than executing the guest. Endpoint
                # status is reread after each bounded host slice; IRQ watches
                # still stop sooner. This changes host polling granularity,
                # never the controller's events or guest deadlines.
                ignored_devices=(self.endpoint.node,),
                after_run=progress)
        except TimeoutError as error:
            raise TimeoutError(f'{label}: virtual scheduling budget exhausted') from error
        if self.board.failure:
            raise RuntimeError(f'{label}: stock execution failed: {self.board.failure}')

    def _status_drained(self):
        # The physical IRQ handler masks the controller and wakes a worker.
        # Wait for restored setup/status admission as well as acknowledgments;
        # temporary all-FFFF masks must never look like control completion.
        # Permanently masked bulk notifications do not block control requests.
        return (not any(self.endpoint.regs[offset] & ~self.endpoint.regs[mask] & 0xffff
                        for offset, mask in ((0x02c, 0x040), (0x030, 0x044), (0x034, 0x048)))
                and not self.endpoint.regs[0x040] & 0x2000
                and not self.endpoint.regs[0x048] & 2)

    def _setup(self, request_type, request, value, index, length, timeout_ms):
        # Event acknowledgment is earlier than IRQ retirement in the stock
        # ISR. Serialize control transactions through that hardware boundary,
        # so the next setup cannot be lost by the previous ISR's tail clear.
        # No firmware callback/task address is part of this host condition.
        def retired():
            irq_retired = getattr(self.endpoint, 'irq_retired', None)
            if irq_retired is not None:
                return self._status_drained() and irq_retired(self.endpoint.contract.irq)
            owner = self.endpoint._route(self.endpoint.contract.irq)
            bank = self.board.interrupts.banks[owner]
            line = self.endpoint.contract.irq
            return (self._status_drained() and not bank.pending & (1 << line)
                    and bank.active != line and bank.injected != line
                    and all(row['line'] != line for row in bank.active_stack))
        yield from self._pump(retired, timeout_ms=timeout_ms, label='previous control IRQ retirement')
        packet = struct.pack('<BBHHH', request_type, request, value, index, length)
        self.endpoint.host_setup(packet)
        yield from self._pump(lambda: self.endpoint.setup_position == 8 and not self.endpoint.regs[0x02c] & 0x2000,
                   timeout_ms=timeout_ms, label='setup')

    def _take(self, address, length, timeout_ms):
        port = dict(self.endpoint.contract.in_endpoints)[address]
        def offered():
            if self.endpoint.tx[port]:
                return True
            if port == 1 and not self.endpoint.regs[0x030] & 4:
                # A NAK/unavailable guest buffer consumes a token. Retry at
                # the declared host quantum until a packet or deadline.
                self.endpoint.host_in_token(address)
            return False
        yield from self._pump(offered, timeout_ms=timeout_ms, label='IN packet')
        return self.endpoint.host_in(address, length)

    def control_read(self, request_type, request, value, index, length, *, timeout_ms=5000):
        if not request_type & 0x80 or not 0 < length <= 65535:
            raise ValueError('Control read requires device-to-host direction and bounded length')
        yield from self._setup(request_type, request, value, index, length, timeout_ms)
        data = bytearray()
        while len(data) < length:
            packet = yield from self._take(0x80, self.endpoint.contract.control_packet_bytes, timeout_ms)
            data.extend(packet)
            if len(packet) < self.endpoint.contract.control_packet_bytes:
                break
        if len(data) > length:
            raise RuntimeError('Stock control response exceeds host request')
        yield from self._pump(self._status_drained, timeout_ms=timeout_ms, label='control IN acknowledgment')
        self.endpoint.host_out(0, b'')
        yield from self._pump(self._status_drained, timeout_ms=timeout_ms, label='control status OUT')
        self.operations.append(dict(operation='control-read', request_type=request_type, request=request,
                                    value=value, index=index, requested=length, data_hex=data.hex()))
        return bytes(data)

    def control_write(self, request_type, request, value, index, data, *, timeout_ms=5000):
        if request_type & 0x80 or type(data) is not bytes or len(data) > 65535:
            raise ValueError('Control write requires host-to-device direction and bounded bytes')
        yield from self._setup(request_type, request, value, index, len(data), timeout_ms)
        for offset in range(0, len(data), self.endpoint.contract.control_packet_bytes):
            packet = data[offset:offset+self.endpoint.contract.control_packet_bytes]
            self.endpoint.host_out(0, packet)
            yield from self._pump(lambda: self.endpoint.rx_positions[0] == len(packet) and self._status_drained(),
                       timeout_ms=timeout_ms, label='control OUT')
        packet = yield from self._take(0x80, self.endpoint.contract.control_packet_bytes, timeout_ms)
        if packet:
            raise RuntimeError('Control write status stage is not a zero-length guest packet')
        yield from self._pump(self._status_drained, timeout_ms=timeout_ms, label='control status IN')
        self.operations.append(dict(operation='control-write', request_type=request_type, request=request,
                                    value=value, index=index, data_hex=data.hex()))
        return len(data)

    def claim_interface(self, interface):
        if interface != 0 or self.claimed:
            raise ValueError('Virtual host supports one unclaimed interface0')
        yield from self._pump(lambda: self.endpoint.regs[0x090] & 6 == 6,
                   timeout_ms=5000, label='stock USB controller enable')
        self.endpoint.host_reset()
        yield from self._pump(self._status_drained, timeout_ms=5000, label='bus reset')
        device = yield from self.control_read(0x80, 6, 0x0100, 0, 18)
        if len(device) != 18 or device[:2] != b'\x12\x01':
            raise RuntimeError('Stock USB device descriptor is malformed')
        yield from self.control_write(0, 5, 1, 0, b'')
        header = yield from self.control_read(0x80, 6, 0x0200, 0, 9)
        if len(header) != 9 or header[1] != 2:
            raise RuntimeError('Stock USB configuration header is malformed')
        length = int.from_bytes(header[2:4], 'little')
        config = yield from self.control_read(0x80, 6, 0x0200, 0, length)
        endpoints = []
        offset = 0
        while offset < len(config):
            size = config[offset]
            if size < 2 or offset + size > len(config):
                raise RuntimeError('Stock USB descriptor extent is malformed')
            if config[offset+1] == 5:
                endpoints.append(dict(address=config[offset+2], kind=config[offset+3] & 3,
                                      max_packet=int.from_bytes(config[offset+4:offset+6], 'little')))
            offset += size
        yield from self.control_write(0, 9, config[5], 0, b'')
        self.enumeration = dict(device_hex=device.hex(), configuration_hex=config.hex(), endpoints=endpoints,
            vid=int.from_bytes(device[8:10], 'little'), pid=int.from_bytes(device[10:12], 'little'))
        self.claimed = True

    def release_interface(self, interface):
        if interface != 0 or not self.claimed:
            raise ValueError('Virtual interface0 is not claimed')
        self.claimed = False  # handle lifetime does not unplug USB or shut down firmware

    def bulk_write(self, endpoint, data, *, timeout_ms):
        if not self.claimed or type(data) is not bytes:
            raise ValueError('Bulk transfer needs a claimed interface and opaque bytes')
        for offset in range(0, len(data), self.endpoint.contract.packet_bytes):
            packet = data[offset:offset+self.endpoint.contract.packet_bytes]
            yield from self._pump(lambda: self.endpoint.rx_positions[1] >= len(self.endpoint.rx[1]),
                       timeout_ms=timeout_ms, label='bulk OUT ready')
            self.endpoint.host_out(endpoint, packet)
            yield from self._pump(lambda: self.endpoint.rx_positions[1] >= len(packet),
                       timeout_ms=timeout_ms, label='bulk OUT consumption')
        self.operations.append(dict(operation='bulk-write', endpoint=endpoint, data_hex=data.hex()))
        return len(data)

    def bulk_read(self, endpoint, length, *, timeout_ms):
        if not self.claimed or type(length) is not int or length <= 0:
            raise ValueError('Bulk transfer needs a claimed interface and positive extent')
        data = bytearray()
        while len(data) < length:
            count = min(self.endpoint.contract.packet_bytes, length - len(data))
            packet = yield from self._take(endpoint, count, timeout_ms)
            data.extend(packet)
            if len(packet) < count:
                break
        data = bytes(data)
        self.operations.append(dict(operation='bulk-read', endpoint=endpoint, requested=length, data_hex=data.hex()))
        return data
