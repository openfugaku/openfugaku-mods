"""Client of the X-H2 Wi-Fi debug agent (decomp/mods/wifi-debug).

One `Agent` is one authenticated TLS 1.3 connection: the pre-shared key proves
the computer to the camera and the camera to the computer. The layouts repeat
decomp/mods/lib/debug-agent/private/protocol.h; the library's tests/test_protocol.py compares them.
"""
from __future__ import annotations

from dataclasses import dataclass
from enum import IntEnum
import hashlib
import secrets
import socket
import ssl
import struct
from typing import Iterable, Sequence

VERSION = 1
PORT = 5533
IDENTITY = 'xh2-wifi-debug'
DATA_BYTES = 0x4000
KEY_BYTES = 32
REQUEST_MAGIC, REPLY_MAGIC = 0x31515844, 0x31525844
REQUEST = struct.Struct('<I2H2I2Q')
REPLY = struct.Struct('<4IQ')
SPAN = struct.Struct('<Q2I')
PATCH_WORD = struct.Struct('<Q2I')
PATCH_WORDS = 256
CALL = struct.Struct('<9Q2I')
AUTHORIZATION = struct.Struct('<16s2I32s')
RECORD = struct.Struct('<4I2I32s2I32s5I24xI')
RETIRED = 8
INFO = struct.Struct(f'<5I4x16s5I2II3Ii5I32sI4I{RECORD.size}s2I8Q{2 * RETIRED}Q')
WRITE_CODE = 1
START_CHECK_ONLY = 1
RESTART_UNPROVEN = 0x54534554
SAVE_COMMITTED_DAMAGED = 1


class Operation(IntEnum):
    INFO = 1
    READ = 2
    READV = 3
    WRITE = 4
    PATCH = 5
    CALL = 6
    SHELL = 7
    FILE_READ = 8
    FILE_WRITE = 9
    FILE_DELETE = 10
    STAGE_BEGIN = 11
    STAGE_DATA = 12
    STAGE_END = 13
    START = 14
    STOP = 15
    SAVE = 16
    TRY = 17
    CONFIRM = 18
    REVERT = 19
    REPAIR = 20
    LOG = 21
    SEED = 22
    RESTART = 23
    NETWORK_OFF = 24


class Status(IntEnum):
    OK = 0
    BAD_REQUEST = 1
    BAD_ADDRESS = 2
    REFUSED = 3
    MISMATCH = 4
    FILE = 5
    BUSY = 6
    FAILED = 7
    UNCERTAIN = 8


class Load(IntEnum):
    """Why a payload was not started."""
    OK = 0
    FILE = 1
    IDENTITY = 2
    HEADER = 3
    ADDRESS = 4
    MEMORY = 5
    CRC = 6
    RUNNING = 7


class Boot(IntEnum):
    SETTLED = 0
    HOLD = 1
    WINDOW = 2
    LOADING = 3


class ChildState(IntEnum):
    NONE = 0
    RUNNING = 1
    FINISHED = 2
    STOPPED = 3
    FAILED = 4
    STARTING = 5


class ChildSource(IntEnum):
    NONE = 0
    COMMITTED = 1
    TRIAL = 2
    LIVE = 3
    PREVIOUS = 4


class Health(IntEnum):
    NONE = 0
    GOOD = 1
    UNCERTAIN = 2


class AgentError(RuntimeError):
    """The camera answered a request with something other than OK."""

    def __init__(self, operation: int, status: Status, value: int):
        self.operation, self.status, self.value = operation, status, value
        name = Operation(operation).name if operation in Operation else f'operation {operation}'
        super().__init__(f'{name}: {status.name} ({value:#x})')


class NotTheAgent(RuntimeError):
    """The peer did not prove that it holds the key."""


class WrongVersion(RuntimeError):
    """The agent on the camera speaks another version of this protocol."""


@dataclass(frozen=True)
class Slot:
    bytes: int
    proven: bool
    sha256: str


@dataclass(frozen=True)
class Record:
    """The current deployment record. Slot numbers are 0 and 1; None is none."""
    sequence: int
    generation: int
    slots: tuple[Slot, Slot]
    committed: int | None
    trial: int | None
    tried: bool
    previous: int | None  # what `revert` goes back to
    original: int | None  # still holds what the SD card started before setup


@dataclass(frozen=True)
class Child:
    state: ChildState
    source: ChildSource
    slot: int
    start_result: int
    started: int
    events: int
    idles: int
    file_bytes: int
    crc32: int
    sha256: str


@dataclass(frozen=True)
class Info:
    firmware: int  # the version as hexadecimal digits, 0x533
    seeded: bool  # this start already has random bytes from a computer
    steady_since: int
    start_number: bytes
    ticks: int
    started: int
    events: int
    idles: int
    last_idle: int
    boot: Boot
    boot_load: Load
    address: str
    child: Child
    health: Health
    current_record: int
    valid_records: tuple[bool, bool]
    record: Record
    staged_bytes: int
    staged_ready: bool
    payloads: tuple[tuple[int, int], ...]  # a payload lies in one of these as a whole
    staging: tuple[int, int]
    agent: tuple[int, int]
    retired: tuple[tuple[int, int], ...]


def _slot_number(value: int) -> int | None:
    return value - 1 if value else None


def decode_record(data: bytes) -> Record:
    (_, _, sequence, generation, a_bytes, a_proven, a_sha, b_bytes, b_proven, b_sha, committed, trial, tried,
     previous, original, _) = RECORD.unpack(data)
    return Record(sequence, generation, (Slot(a_bytes, bool(a_proven), a_sha.hex()),
                                         Slot(b_bytes, bool(b_proven), b_sha.hex())),
                  _slot_number(committed), _slot_number(trial), bool(tried), _slot_number(previous),
                  _slot_number(original))


def decode_info(data: bytes) -> Info:
    if len(data) < 8 or struct.unpack_from('<2I', data) != (VERSION, INFO.size) or len(data) != INFO.size:
        raise WrongVersion('The agent on the camera is not from this checkout: run setup again with its SD card')
    (_, _, firmware, seeded, steady_since, start_number, ticks, started, events, idles, last_idle, boot, boot_load, address, state, source,
     slot, start_result, child_started, child_events, child_idles, file_bytes, crc32, sha256, retired_count, health,
     current, valid_a, valid_b, record, staged_bytes, staged_ready, *ranges) = INFO.unpack(data)
    pairs = list(zip(ranges[::2], ranges[1::2]))
    return Info(firmware, bool(seeded), steady_since, start_number, ticks, started, events, idles, last_idle, Boot(boot),
                Load(boot_load), socket.inet_ntoa(address.to_bytes(4, 'big')),
                Child(ChildState(state), ChildSource(source), slot, start_result, child_started, child_events,
                      child_idles, file_bytes, crc32, sha256.hex()),
                Health(health), current, (bool(valid_a), bool(valid_b)), decode_record(record), staged_bytes,
                bool(staged_ready), tuple(pairs[:2]), *pairs[2:4], tuple(pairs[4:4 + retired_count]))


def _context(key: bytes) -> ssl.SSLContext:
    if len(key) != KEY_BYTES:
        raise ValueError(f'The key has {len(key)} bytes, not {KEY_BYTES}')
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    # No certificates: the handshake completes only with a peer that has the key.
    context.check_hostname = False
    context.verify_mode = ssl.CERT_NONE
    context.minimum_version = ssl.TLSVersion.TLSv1_3
    context.set_psk_client_callback(lambda hint: (IDENTITY, key))
    return context


class Agent:
    """Blocking requests over one connection. Use as a context manager."""

    def __init__(self, host: str, key: bytes, port: int = PORT, *, connect_timeout: float = 5.0,
                 timeout: float = 30.0, connected: socket.socket | None = None, read_only: bool = False):
        """With `read_only` the camera writes nothing to its SD card for this connection, so it may be
        switched off at any moment."""
        self.host, self.port = host, port
        raw = connected or socket.create_connection((host, port), connect_timeout)
        try:
            raw.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            raw.settimeout(max(connect_timeout, 12.0))
            self._socket = _context(key).wrap_socket(raw)
            if self._socket.getpeercert(binary_form=True) is not None:
                raise NotTheAgent('The peer used a certificate instead of the shared key')
        except BaseException:
            raw.close()
            raise
        self._socket.settimeout(timeout)
        self._timeout = timeout
        self._tag = 0
        try:
            if not self.info().seeded and not read_only:
                self.request(Operation.SEED, secrets.token_bytes(32))
        except BaseException:
            self.close()
            raise

    def __enter__(self) -> Agent:
        return self

    def __exit__(self, *_) -> None:
        self.close()

    def close(self) -> None:
        self._socket.close()

    def _receive(self, size: int) -> bytes:
        parts = bytearray()
        while len(parts) < size:
            part = self._socket.recv(size - len(parts))
            if not part:
                raise ConnectionError('The camera closed the connection')
            parts += part
        return bytes(parts)

    def request(self, operation: int, data: bytes = b'', a: int = 0, b: int = 0, *, flags: int = 0,
                timeout: float | None = None) -> tuple[int, bytes]:
        """One request; the reply's value and data. AgentError unless its status is OK."""
        if len(data) > DATA_BYTES:
            raise ValueError(f'{len(data)} bytes do not fit one request')
        self._tag = (self._tag + 1) & 0xffffffff
        self._socket.settimeout(timeout or self._timeout)
        self._socket.sendall(REQUEST.pack(REQUEST_MAGIC, operation, flags, self._tag, len(data), a, b) + data)
        magic, status, tag, size, value = REPLY.unpack(self._receive(REPLY.size))
        if magic != REPLY_MAGIC or tag != self._tag or size > DATA_BYTES:
            self.close()
            raise ConnectionError('The reply is not one to this request')
        reply = self._receive(size)
        if status != Status.OK:
            raise AgentError(operation, Status(status), value)
        return value, reply

    # State
    def info(self) -> Info:
        return decode_info(self.request(Operation.INFO)[1])

    def log(self, position: int = 0) -> tuple[int, str]:
        """The log from `position` on, and the position to continue from."""
        first, text = self.request(Operation.LOG, a=position)
        return first + len(text), text.decode('ascii', 'replace')

    # Memory
    def read(self, address: int, size: int) -> bytes:
        return b''.join(self.request(Operation.READ, a=address + at, b=min(DATA_BYTES, size - at))[1]
                        for at in range(0, size, DATA_BYTES))

    def read_many(self, spans: Sequence[tuple[int, int]]) -> list[bytes]:
        """Each span is at most DATA_BYTES long; as many as fit go in one request."""
        out: list[bytes] = []
        batch: list[tuple[int, int]] = []

        def flush() -> None:
            _, joined = self.request(Operation.READV, b''.join(SPAN.pack(a, n, 0) for a, n in batch))
            at = 0
            for _, size in batch:
                out.append(joined[at:at + size])
                at += size
            batch.clear()
        for address, size in spans:
            if batch and (sum(n for _, n in batch) + size > DATA_BYTES or
                          (len(batch) + 1) * SPAN.size > DATA_BYTES):
                flush()
            batch.append((address, size))
        if batch:
            flush()
        return out

    def write(self, address: int, data: bytes, *, code: bool = False) -> None:
        for at in range(0, len(data), DATA_BYTES):
            self.request(Operation.WRITE, data[at:at + DATA_BYTES], a=address + at, flags=WRITE_CODE if code else 0)

    def patch(self, words: Iterable[tuple[int, int, int]]) -> None:
        """Replace (address, expected, new) words on the UI task, in order; none when one is not as expected."""
        rows = list(words)
        if len(rows) > PATCH_WORDS:
            raise ValueError(f'{len(rows)} words do not fit one patch of {PATCH_WORDS}')
        if rows:
            self.request(Operation.PATCH, b''.join(PATCH_WORD.pack(*row) for row in rows))

    def call(self, address: int, *arguments: int, ui: bool = False, wait: float = 5.0) -> int:
        """Call camera code and return x0."""
        if len(arguments) > 8:
            raise ValueError('At most eight arguments')
        padded = [*(a & (1 << 64) - 1 for a in arguments), *[0] * (8 - len(arguments))]
        return self.request(Operation.CALL, CALL.pack(address, *padded, ui, int(wait * 1000)),
                            timeout=wait + 70)[0]

    def shell(self, command: str) -> str:
        """One command on the camera's Linux side."""
        return self.request(Operation.SHELL, command.encode(), timeout=120)[1].decode('utf-8', 'replace')

    # SD card files
    def file_read(self, path: str) -> bytes:
        parts = bytearray()
        while True:
            count, data = self.request(Operation.FILE_READ, path.encode('ascii'), a=len(parts), b=DATA_BYTES)
            parts += data
            if count < DATA_BYTES:
                return bytes(parts)

    def file_write(self, path: str, data: bytes) -> None:
        self.stage(data)
        self.request(Operation.FILE_WRITE, path.encode('ascii'), timeout=120)

    def file_delete(self, path: str) -> None:
        self.request(Operation.FILE_DELETE, path.encode('ascii'))

    # Payloads
    def stage(self, data: bytes) -> str:
        """Put data in the staging area and have the camera check its SHA-256."""
        self.request(Operation.STAGE_BEGIN, a=len(data))
        for at in range(0, len(data), DATA_BYTES):
            self.request(Operation.STAGE_DATA, data[at:at + DATA_BYTES], a=at)
        digest = hashlib.sha256(data)
        self.request(Operation.STAGE_END, digest.digest())
        return digest.hexdigest()

    def start(self, *, check_only: bool = False) -> None:
        """Start the staged payload now, or only ask whether it could be loaded."""
        self.request(Operation.START, a=START_CHECK_ONLY if check_only else 0)

    def stop(self) -> None:
        self.request(Operation.STOP)

    def save(self) -> int:
        """Keep the staged payload on the SD card as the trial; its generation."""
        return self.request(Operation.SAVE, timeout=120)[0]

    @staticmethod
    def _authorization(info: Info, slot: int, generation: int, sha256: str) -> bytes:
        return AUTHORIZATION.pack(info.start_number, generation, slot, bytes.fromhex(sha256))

    def try_trial(self, info: Info, slot: int, generation: int, sha256: str) -> None:
        self.request(Operation.TRY, self._authorization(info, slot, generation, sha256), timeout=120)

    def confirm(self, info: Info, slot: int, generation: int, sha256: str) -> None:
        self.request(Operation.CONFIRM, self._authorization(info, slot, generation, sha256), timeout=120)

    def revert(self, record: Record) -> None:
        """Drop `record`'s trial or, without one, swap its committed payload. REFUSED once the camera's differs."""
        committed, trial = (0 if slot is None else slot + 1 for slot in (record.committed, record.trial))
        self.request(Operation.REVERT, a=record.generation, b=committed | trial << 8, timeout=120)

    def repair(self, record: int) -> None:
        self.request(Operation.REPAIR, a=record, timeout=120)

    def restart(self, seconds: int) -> None:
        """Power off with a wake-up. Never seen to work on an X-H2 yet."""
        self.request(Operation.RESTART, a=seconds, b=RESTART_UNPROVEN)

    def network_off(self) -> None:
        self.request(Operation.NETWORK_OFF)
