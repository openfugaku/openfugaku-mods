"""A USB host on an emulated board's DWC3: control transfers on endpoint 0 and PTP over bulk endpoints.

The board runs in short steps while a transaction waits for its reply. Physical endpoints follow the
DWC3 numbering: 0/1 are endpoint 0 OUT/IN, 2 is bulk OUT 0x01, 3 bulk IN 0x81 and 5 bulk IN 0x82.
"""
import struct

VENDOR_FUJIFILM, PRODUCT_DEBUG = 0x04cb, 0xff80


# Consecutive host runs that advance neither instructions nor virtual time before a transfer gives up.
STALL_RUNS = 1000


def physical_endpoint(address):
    """The DWC3 physical endpoint of a USB endpoint address: twice the number, plus one for IN."""
    return (address & 0x0f) * 2 + (address >> 7)


def device_identity(device):
    """(vendor, product) of a device descriptor."""
    return struct.unpack_from('<HH', device, 8)


def bulk_pair(configuration):
    """(IN, OUT) bulk endpoint addresses of a configuration descriptor: interrupt and isochronous
    endpoints are not transfer endpoints of the session, and there must be exactly one of each direction."""
    found = {0x80: [], 0x00: []}
    offset = 0
    while offset + 2 <= len(configuration) and configuration[offset]:
        if configuration[offset + 1] == 5:
            address = configuration[offset + 2]
            if address & 0x0f and configuration[offset + 3] & 3 == 2:
                found[address & 0x80].append(address)
        offset += configuration[offset]
    if len(found[0x80]) != 1 or len(found[0x00]) != 1:
        raise RuntimeError(f'Expected one bulk IN and one bulk OUT endpoint, found {found}')
    return found[0x80][0], found[0x00][0]


class DeviceLost(RuntimeError):
    """The device stopped answering because its supply went down, not because a transfer failed."""


class UsbHost:
    """`powered`, when given, says whether the device still has its supply; a host never runs
    a board that has powered down, since running it would carry it through its wake alarm.
    `step_ticks` bounds each run in virtual time (the board's `until`), so a board that powers
    off stops there instead of running on to its wake time within the same step."""

    def __init__(self, board, *, step=200_000, limit=400_000_000, powered=None, step_ticks=None):
        self.board, self.step, self.limit, self.powered = board, step, limit, powered
        self.step_ticks = step_ticks
        self.stalled = 0
        # The last transfer error, which the session above may have turned into a closed session.
        self.last_error = None

    def _check_powered(self):
        if self.powered is not None and not self.powered():
            raise DeviceLost('The device lost its supply during the transfer')

    def _run(self):
        # Checked before the run as well: running a board that is off carries it through its wake.
        self._check_powered()
        before = self.board.virtual_ticks, self.board.instructions
        if self.step_ticks is None:
            self.board.run(self.step)
        else:
            self.board.run(self.step, until=self.board.virtual_ticks + self.step_ticks)
        # The instruction limit never ends a wait on a board that executes nothing and has no timed event
        # left: it would spin the host forever.
        self.stalled = self.stalled + 1 if (self.board.virtual_ticks, self.board.instructions) == before else 0
        if self.stalled >= STALL_RUNS:
            raise TimeoutError(f'The board made no execution or time progress in {STALL_RUNS} consecutive runs '
                               f'(virtual time {before[0]} ns, {before[1]} instructions)')
        if self.board.failure:
            raise RuntimeError(self.board.failure)
        self._check_powered()

    def transaction(self, endpoint, *, setup=False, out=None, retries=100_000):
        """One transaction, repeated while NAKed: 'Ack', 'Stall' or the IN data.

        The instruction limit bounds the retries as well as each reply."""
        try:
            return self._transaction(endpoint, setup, out, retries)
        except Exception as error:
            self.last_error = repr(error)
            raise

    def _transaction(self, endpoint, setup, out, retries):
        start = self.board.instructions
        self._check_powered()
        for _ in range(retries):
            ident = self.board.usb_transaction(endpoint, setup=setup, out=out)
            while (reply := self.board.usb_reply(ident)) is None:
                if self.board.instructions - start > self.limit:
                    raise TimeoutError(f'USB transaction {ident} on endpoint {endpoint}')
                self._run()
            self.board.usb_consume_reply(ident)
            if reply != 'Nak':
                return bytes(reply['Data']) if isinstance(reply, dict) else reply
            if self.board.instructions - start > self.limit:
                break
            self._run()
        raise TimeoutError(f'USB endpoint {endpoint} kept NAKing')

    def control(self, request_type, request, value, index, length=0, data=b'', max_packet=64):
        """A control transfer; returns the IN data stage, or b'' for OUT requests."""
        setup = struct.pack('<BBHHH', request_type, request, value, index,
                            length if request_type & 0x80 else len(data))
        if self.transaction(0, setup=True, out=setup) != 'Ack':
            raise RuntimeError('SETUP not acknowledged')
        if request_type & 0x80:
            received = b''
            while len(received) < length:
                chunk = self.transaction(1)
                if not isinstance(chunk, bytes):
                    raise RuntimeError(f'IN data stage: {chunk}')
                received += chunk
                if len(chunk) < max_packet:
                    break
            if self.transaction(0, out=b'') != 'Ack':
                raise RuntimeError('status OUT not acknowledged')
            return received
        for i in range(0, len(data), max_packet):
            if self.transaction(0, out=data[i:i + max_packet]) != 'Ack':
                raise RuntimeError('OUT data stage not acknowledged')
        if self.transaction(1) != b'':
            raise RuntimeError('status IN not empty')
        return b''

    def enumerate(self, address=7):
        """Device and configuration descriptors, address and configuration, as a host does after a reset."""
        device = self.control(0x80, 6, 0x100, 0, 18)
        self.control(0x00, 5, address, 0)
        header = self.control(0x80, 6, 0x200, 0, 9)
        configuration = self.control(0x80, 6, 0x200, 0, struct.unpack_from('<H', header, 2)[0])
        self.control(0x00, 9, configuration[5], 0)
        return device, configuration


class Ptp:
    """PTP containers (length, type, code, transaction id) on a bulk endpoint pair."""
    COMMAND, DATA, RESPONSE = 1, 2, 3

    def __init__(self, host, *, out_endpoint=2, in_endpoint=3, packet=512):
        self.host, self.out_endpoint, self.in_endpoint, self.packet = host, out_endpoint, in_endpoint, packet
        self.transaction_id = 0

    def _send(self, kind, code, payload):
        data = struct.pack('<IHHI', 12 + len(payload), kind, code, self.transaction_id) + payload
        for i in range(0, len(data), self.packet):
            if self.host.transaction(self.out_endpoint, out=data[i:i + self.packet]) != 'Ack':
                raise RuntimeError('bulk OUT not acknowledged')
        if len(data) % self.packet == 0:
            self.host.transaction(self.out_endpoint, out=b'')

    def _receive(self):
        data = self.host.transaction(self.in_endpoint)
        length, kind, code, _ = struct.unpack_from('<IHHI', data)
        while len(data) < length:
            chunk = self.host.transaction(self.in_endpoint)
            data += chunk
            if len(chunk) < self.packet:
                break
        return kind, code, data[12:length]

    def operation(self, code, params=(), data_out=None):
        """Run one operation: (response code, response parameters, data phase or None)."""
        self.transaction_id += 1
        self._send(self.COMMAND, code, struct.pack(f'<{len(params)}I', *params))
        if data_out is not None:
            self._send(self.DATA, code, data_out)
        data = None
        while True:
            kind, response, payload = self._receive()
            if kind == self.DATA:
                data = payload
            elif kind == self.RESPONSE:
                return response, struct.unpack(f'<{len(payload) // 4}I', payload[:len(payload) // 4 * 4]), data
