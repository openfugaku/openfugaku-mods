"""The phone side of WIRELESS COMMUNICATION: a client that receives the photo the camera sends.

The emulated camera serves its own network, a virtual phone joins it (`@phone(JOINING)`), and
this client reaches the camera's picture-transfer service through that phone's TCP bridge, as a
companion app does.
"""
import io
import socket
import struct
import threading
import time

CAMERA_PORT = 55740
FILE = 1                   # the only object while a photo is offered
OK = 0x2001
CAMERA_STATE, FUNCTION_MODE = 0xdf00, 0xdf01
VERSIONS = 0xdf22, 0xdf24, 0xdf25, 0xdf21, 0xd220, 0xd222
ECHOED = 0xdf22, 0xdf25, 0xdf21  # the app answers these versions with the camera's own
EVENTS, WHOLE_FILE = 0xd212, 0xd227
RECEIVE = 8                # FUNCTION_MODE: receive the photo shown in playback
OFFERING = 1, 8            # CAMERA_STATE while the camera offers a photo


# The virtual phone, bridging a port of this computer, chosen when the camera opens, to the camera.
JOINING = dict(address=[2, 0, 0, 0, 0, 2], bridge=[dict(host_port=0, camera_port=CAMERA_PORT)])


# The camera scans before it starts its own network, and the radio model ends a scan only when a
# network is in range.
NEIGHBOR = dict(ssid='NEIGHBOR', bssid=[2, 0, 0, 0, 0, 9], channel=6, rcpi=180, gateway=[192, 168, 4, 1],
                dns_servers=[[192, 168, 4, 1], [1, 1, 1, 1]], hostname='neighbor.local', host=[192, 168, 4, 2],
                host_port=8080, wpa2_passphrase='fujimod-test', local_port=18080)


END = b'\xff\xd9'      # a file without it at its end is not a complete photo


def with_thumbnail(exif, thumbnail):
    """EXIF data with this JPEG as its thumbnail (IFD1), which every camera file has."""
    tiff = exif[6:] + bytes(len(exif) % 2)
    order = '<' if tiff[:2] == b'II' else '>'
    first, = struct.unpack_from(order + 'I', tiff, 4)
    link = first + 2 + 12 * struct.unpack_from(order + 'H', tiff, first)[0]
    entries = (0x0103, 3, 6), (0x0201, 4, len(tiff) + 2 + 12 * 3 + 4), (0x0202, 4, len(thumbnail))
    ifd = struct.pack(order + 'H', len(entries))
    for tag, kind, value in entries:
        ifd += struct.pack(order + 'HHI', tag, kind, 1) + struct.pack(order + ('HH' if kind == 3 else 'I'),
                                                                      *((value, 0) if kind == 3 else (value,)))
    return exif[:6] + tiff[:link] + struct.pack(order + 'I', len(tiff)) + tiff[link + 4:] + ifd + bytes(4) + thumbnail


def photo(size, width=4896, height=3264):
    """A full-size JPEG of exactly `size` bytes: noise, then more noise and a second end marker.

    No two places in the file hold the same bytes, so a misplaced piece shows."""
    import numpy as np
    from PIL import Image

    exif = Image.Exif()
    exif[0x010f], exif[0x0110], exif[0x0112], exif[0x0132] = 'FUJIFILM', 'X-E2S', 1, '2026:01:01 12:00:00'
    detail = exif.get_ifd(0x8769)
    detail[0x9000], detail[0x9003], detail[0x9004] = b'0230', '2026:01:01 12:00:00', '2026:01:01 12:00:00'
    detail[0xa002], detail[0xa003] = width, height
    random = np.random.default_rng(size)
    tile = random.integers(0, 256, (height // 12, width // 12, 1), dtype=np.uint8)
    pixels = np.repeat(np.tile(tile, (12, 12, 1)), 3, axis=2)
    thumbnail = io.BytesIO()
    Image.fromarray(pixels[:120, :160]).save(thumbnail, 'JPEG', subsampling='4:2:2')
    exif = with_thumbnail(exif.tobytes(), thumbnail.getvalue())
    for quality in (95, 80, 50):
        data = io.BytesIO()
        Image.fromarray(pixels).save(data, 'JPEG', quality=quality, subsampling='4:2:2', exif=exif)
        padding = size - len(data.getvalue()) - len(END)
        if padding >= 0:
            return data.getvalue() + random.bytes(padding) + END
    raise ValueError(f'No full-size photo fits {size} bytes')


class Phone:
    """Receives the offered photos on its own thread, while the guide drives the camera."""

    def __init__(self, camera, *, part=1 << 20, leave_after=None, hold_at=None, photos=1,
                 ranges=(), early=None, abandon=None):
        self.host_port = camera.phone['bridge'][0]['host_port']
        self.part, self.photos = part, photos
        self.received = []              # the photos that arrived whole
        self.leave_after = leave_after  # drop the connection once this much has arrived
        self.hold_at = hold_at          # ask for nothing more once this much has arrived, until go_on()
        self.holding = False
        self.ranges = ranges            # (offset, length) asked for before the file is fetched in order
        self.early = early              # (first, second, seconds): ask for both at once, then read nothing for a while
        self.answers = []               # the camera's status and bytes for each of those
        self.abandon = abandon          # (offset, length, bytes): drop the connection inside this answer
        self._go_on = threading.Event()
        self.asked = self.done = self.left = False
        self.state = self.offered = self.error = None
        self.data = bytearray()
        self._stop = threading.Event()
        self._transaction = 0
        self._thread = threading.Thread(target=self._run, daemon=True)

    def join(self):
        """Start looking for the camera."""
        self._thread.start()

    def go_on(self):
        """Ask for the rest after hold_at."""
        self._go_on.set()

    def __enter__(self):
        return self

    def __exit__(self, *_error):
        self._stop.set()
        self._go_on.set()

    @property
    def finished(self):
        return self.done or self.left or self.error is not None

    def _run(self):
        try:
            self._connect()
            self._receive()
        except (OSError, EOFError, ValueError) as error:
            if not self._stop.is_set():
                self.error = repr(error)
        finally:
            if hasattr(self, '_socket'):
                self._socket.close()

    def _connect(self):
        end = time.monotonic() + 120
        while True:
            try:
                self._socket = socket.create_connection(('127.0.0.1', self.host_port), timeout=120)
                break
            except OSError:
                if time.monotonic() > end or self._stop.is_set():
                    raise
                time.sleep(.1)
        guid = bytes.fromhex('ada5485d87b27f0bd3d5ded002780800')
        name = 'fujimod'.encode('utf-16le').ljust(54, b'\0')
        self._socket.sendall(struct.pack('<III', 82, 1, 0x8f53e4f2) + guid + name)
        self._packet()
        self._operation(0x1002, 1)

    def _read(self, count):
        data = bytearray()
        while len(data) < count:
            piece = self._socket.recv(min(1 << 16, count - len(data)))
            if not piece:
                raise EOFError(f'The camera closed the connection after {len(data)} of {count} bytes')
            data += piece
        return bytes(data)

    def _packet(self):
        return self._read(struct.unpack('<I', self._read(4))[0] - 4)

    def _ask(self, code, *parameters, data=None):
        self._transaction += 1
        self._socket.sendall(struct.pack('<IHHI', 12 + 4 * len(parameters), 1, code, self._transaction)
                             + b''.join(struct.pack('<I', value) for value in parameters))
        if data is not None:
            self._socket.sendall(struct.pack('<IHHI', 12 + len(data), 2, code, self._transaction) + data)

    def _operation(self, code, *parameters, data=None):
        self._ask(code, *parameters, data=data)
        return self._answer()

    def _answer(self):
        """The status and data of the oldest request not answered yet."""
        body = b''
        while True:
            packet = self._packet()
            kind, status, _transaction = struct.unpack('<HHI', packet[:8])
            if kind == 2:
                body = packet[8:]
            elif kind == 3:
                return status, body

    def _set(self, code, data):
        return self._operation(0x1016, code, data=data)[0]

    def _camera_state(self):
        events = self._operation(0x1015, EVENTS)[1]
        for at in range(2, len(events) - 5, 6):
            code, value = struct.unpack_from('<HI', events, at)
            if code == CAMERA_STATE:
                self.state = value
        return self.state

    def _receive(self):
        while not self._stop.is_set():
            state = self._camera_state()
            if state in OFFERING:
                self._take()
                if self.done or self.left:
                    return
                continue
            if state and not self.asked:
                self._set(FUNCTION_MODE, struct.pack('<H', RECEIVE))
                for code in VERSIONS:
                    _status, value = self._operation(0x1015, code)
                    if value and code in ECHOED:
                        self._set(code, value)
                self.asked = True
            time.sleep(.05)

    def _take(self):
        self.data = bytearray()
        self._set(WHOLE_FILE, struct.pack('<H', 1))
        self.offered, = struct.unpack_from('<I', self._operation(0x1008, FILE)[1], 8)
        for offset, length in self.ranges:
            self.answers.append(self._operation(0x101b, FILE, offset, length))
        if self.early:
            *requests, seconds = self.early
            for request in requests:
                self._ask(0x101b, FILE, *request)
            self._stop.wait(seconds)
            self.answers += [self._answer() for _ in requests]
        if self.abandon:
            offset, length, count = self.abandon
            self._ask(0x101b, FILE, offset, length)
            self._read(count)
            self.left = True
            return
        while len(self.data) < self.offered:
            status, body = self._operation(0x101b, FILE, len(self.data), min(self.part, self.offered - len(self.data)))
            if status != OK or not body:
                raise ValueError(f'The camera answered {status:#x} with {len(body)} bytes at {len(self.data)}')
            self.data += body
            if self.leave_after is not None and len(self.data) >= self.leave_after:
                self.left = True
                return
            if self.hold_at is not None and len(self.data) >= self.hold_at and not self._go_on.is_set():
                self.holding = True
                self._go_on.wait()
                self.holding = False
        self._set(WHOLE_FILE, struct.pack('<H', 0))
        self.received.append(bytes(self.data))
        self.state = 0                 # the camera reports the next offer as a change
        self.done = len(self.received) == self.photos
        self._stop.wait(1 if self.done else 0)
