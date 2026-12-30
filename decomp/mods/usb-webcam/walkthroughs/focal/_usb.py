"""The USB cable, the computer at its other end and the camera state the usb-webcam guides read.

The computer is the emulated host of `tools.emulator.usb_host`: every byte it gets is what the firmware's USB
stack put on the emulated controller. Nothing here calls into the firmware. What a guide changes by hand is a
declared fixture: stock's USB debugging configuration value in RAM (`set_debugging`, what the debug gate card
writes on the camera) and what stock reads as its PC CONNECTION MODE setting (`connection_mode`), which the
guides use for stock's own tether device with the row OFF. With the row ON the row itself asks for the tether
connection, and the fixture is off.

A video host is three requests (USB Video Class 1.10, one bulk IN endpoint): PROBE and COMMIT on the control
endpoint choose the frame size and start the stream, and every frame is then one bulk payload of whole
packets ending with a short one. CLEAR_FEATURE(ENDPOINT_HALT) on the video endpoint stops it, as Linux and
Windows do for a bulk stream. SET_FEATURE(ENDPOINT_HALT) and GET_STATUS are what a USB compliance test adds: a
halted endpoint answers STALL and says so until the halt is cleared."""
import ctypes
import io
import json
import struct

from tools.emulator.usb_host import Ptp, UsbHost, bulk_pair, device_identity, physical_endpoint
from tools.walkthroughs.ready_waits import tick_rate

USB_DEBUGGING = 0xf7                    # stock's USB debugging configuration value
MODE_CARD_READER, MODE_DEBUG, MODE_TETHER = 2, 3, 4     # stock's usb_function_mode
PRIORITY_CAMERA, PRIORITY_HOST = 1, 0   # stock's ui_pc_control_mode (PTP property 0xD207 is 1 and 2)
FRAME_SIZES = {1: (1024, 768), 2: (640, 480), 3: (320, 240)}    # UVC frame index -> picture size
VIDEO_IN = 0x81
# Guest instructions a wait may take. The cable handler, the tether start and the first live frame each take a
# few guest seconds; the declared execution clock makes a guest second about 330M instructions.
CONNECT_INSTRUCTIONS = 8_000_000_000
FIRST_PACKET_INSTRUCTIONS = 12_000_000_000
PACKET_INSTRUCTIONS = 2_000_000_000
STEP_INSTRUCTIONS = 200_000
# NAKs after which a control data stage counts as not coming (each retry runs one step): about one guest second.
REFUSAL_RETRIES = 1500


class _Board:
    """The camera's board for `UsbHost`: each run goes through the camera's own run step, so the guide's
    display samples and probes keep running while the host waits for a reply."""

    def __init__(self, camera):
        self._camera, self._board = camera, camera.board

    def run(self, limit):
        self._camera._run(limit)

    def __getattr__(self, name):
        return getattr(self._board, name)


def run_for(camera, instructions):
    end = camera.board.instructions + instructions
    while camera.board.instructions < end:
        camera._run(min(STEP_INSTRUCTIONS * 5, end - camera.board.instructions))


def wait(camera, predicate, description, instructions=CONNECT_INSTRUCTIONS):
    end = camera.board.instructions + instructions
    while not predicate():
        if camera.board.instructions >= end:
            raise TimeoutError(f'timed out waiting for {description}: {camera.state()}')
        camera._run(STEP_INSTRUCTIONS * 5)


def silent(camera, seconds):
    """The host sends nothing for `seconds` of camera time. A computer suspends the port of a video device nobody
    uses (Linux: 2 s after the plug or a stop) and resumes it at the next use. Stock asks its USB controller for
    no suspend or resume event and never reads the link state after the start,
    so to the firmware a suspended port is a silent bus; the emulated
    controller has no suspend of its own. Stock's USB task reports the bus idle to the UI about 10 s after the
    last controller event (measured on this image)."""
    end = camera.board.virtual_ticks + seconds * tick_rate(camera)
    while camera.board.virtual_ticks < end:
        camera._run(STEP_INSTRUCTIONS * 5)


def plug(camera):
    """Plug the cable into a computer: VBUS and the link, the firmware's own controller start, a bus reset.

    The times are a computer's (USB 2.0, 7.1.7.3 and 7.1.7.5): 100 ms from the connect to the reset, 50 ms of reset
    and 10 ms after it; the emulated reset takes no time. Stock handles the reset about 110 ms after its controller
    start, and stalls and restarts endpoint 0 for it. A request that comes earlier can fall between the two, and its
    status stage is then stalled, with and without the mod."""
    board = camera.board
    board.set_usb_cable(True)
    wait(camera, board.usb_running, 'the camera to start its USB controller')
    silent(camera, 0.1)
    board.usb_bus_reset()
    silent(camera, 0.06)
    return UsbHost(_Board(camera), step=STEP_INSTRUCTIONS, limit=PACKET_INSTRUCTIONS)


def unplug(camera):
    board = camera.board
    board.set_usb_cable(False)
    wait(camera, lambda: not board.usb_running(), 'the camera to stop its USB controller')
    # The UI leaves its connection screen after the controller stopped.
    camera.settle(camera.catalog.data['execution']['quiet_instructions'])


def control_in(host, request_type, request, value, index, length, max_packet=64):
    """A device-to-host control request: its data, or None when the camera refuses it. The emulated controller
    shows a stalled data stage as NAK and reports the stall on the status stage; the next SETUP clears it."""
    setup = struct.pack('<BBHHH', request_type, request, value, index, length)
    assert host.transaction(0, setup=True, out=setup) == 'Ack'
    received = b''
    while len(received) < length:
        try:
            chunk = host.transaction(1, retries=REFUSAL_RETRIES)
        except TimeoutError:
            assert not received, received.hex()
            assert host.transaction(0, out=b'', retries=REFUSAL_RETRIES) == 'Stall'
            return None
        assert isinstance(chunk, bytes), chunk
        received += chunk
        if len(chunk) < max_packet:
            break
    assert host.transaction(0, out=b'') == 'Ack'
    return received


def optional(host, request_type, request, value, index, length):
    """A device-to-host control request's data as hex, or 'refused'."""
    data = control_in(host, request_type, request, value, index, length)
    return 'refused' if data is None else data.hex()


def identity(camera, host):
    """Everything a computer learns when it enumerates the camera, as hex strings: the descriptors by standard
    requests, the address and configuration set as a host does, and stock's function mode word."""
    device, configuration = host.enumerate()
    seen = dict(device=device.hex(), configuration=configuration.hex(),
                vendor_product='%04x:%04x' % device_identity(device))
    seen['strings'] = [optional(host, 0x80, 6, 0x300 | index, 0x409 if index else 0, 255) for index in range(4)]
    seen['bos'] = optional(host, 0x80, 6, 0xf00, 0, 64)
    seen['qualifier'] = optional(host, 0x80, 6, 0x600, 0, 10)
    seen['other_speed'] = optional(host, 0x80, 6, 0x700, 0, 9)
    seen['function_mode'] = camera.read(camera.stock_address('usb_function_mode'), 1)[0]
    return seen


def ptp_session(host, configuration):
    """A short stock PTP exchange over the tether connection's bulk endpoints: device info, session, storage
    IDs, one Fujifilm property description. Returns every response code, parameter and data phase as hex."""
    bulk_in, bulk_out = bulk_pair(configuration)
    ptp = Ptp(host, out_endpoint=physical_endpoint(bulk_out), in_endpoint=physical_endpoint(bulk_in))
    exchange = []
    for name, code, params in (('GetDeviceInfo', 0x1001, ()), ('OpenSession', 0x1002, (1,)),
                               ('GetStorageIDs', 0x1004, ()), ('GetDevicePropDesc 0xD207', 0x1014, (0xd207,)),
                               ('GetDevicePropValue 0xD174', 0x1015, (0xd174,)), ('CloseSession', 0x1003, ())):
        response, parameters, data = ptp.operation(code, params)
        exchange.append(dict(operation=name, response=hex(response), parameters=[hex(p) for p in parameters],
                             data=None if data is None else data.hex()))
    return exchange


def descriptors(configuration):
    """The configuration descriptor as its list of descriptors."""
    out, offset = [], 0
    while offset < len(configuration):
        assert configuration[offset], configuration.hex()
        out.append(configuration[offset:offset + configuration[offset]])
        offset += configuration[offset]
    assert offset == len(configuration)
    return out


class Uvc:
    """lib/uvc compiled for the host: the descriptors the mod's own library builds from stock's."""

    def __init__(self, root):
        from tools.ctest.ninja import HostBuilder, HostLink, HostObject
        source = root / 'decomp/mods/lib/uvc'
        obj = HostObject(source / 'uvc.c', ('-fPIC', f'-I{source / "include"}'), optional_warnings=False)
        self.library = ctypes.CDLL(str(HostBuilder(root, cc='cc').build_library(HostLink('usb-webcam-guide-uvc', (obj,)))))
        self.library.uvc_build_config.restype = ctypes.c_uint32
        self.library.uvc_build_string.restype = ctypes.c_uint32

    def device(self, stock, vendor, product):
        out = ctypes.create_string_buffer(bytes(stock), len(stock))
        self.library.uvc_patch_device(out, ctypes.c_uint16(vendor), ctypes.c_uint16(product))
        return out.raw

    def configuration(self, stock, name_string):
        out = ctypes.create_string_buffer(256)
        length = self.library.uvc_build_config(bytes(stock), ctypes.c_uint32(len(stock)), ctypes.c_uint8(name_string),
                                               out, ctypes.c_uint32(256))
        assert length, 'lib/uvc built no configuration from the stock descriptor'
        return out.raw[:length]

    def string(self, *parts):
        array = (ctypes.c_char_p * len(parts))(*[part.encode('ascii') for part in parts])
        out = ctypes.create_string_buffer(255)
        length = self.library.uvc_build_string(array, ctypes.c_uint32(len(parts)), out, ctypes.c_uint32(255))
        assert length
        return out.raw[:length]


def usb_ids(root):
    """(vendor, product) from the mod's usb_id.h, the one place they are written."""
    import re
    text = (root / 'decomp/mods/usb-webcam/usb_id.h').read_text()
    return tuple(int(re.search(name + r'\s*=\s*(0x[0-9a-fA-F]+)', text).group(1), 16)
                 for name in ('USB_WEBCAM_VENDOR_ID', 'USB_WEBCAM_PRODUCT_ID'))


# The video host

def probe(host, frame):
    """PROBE the frame index and return the camera's answer (26 bytes, UVC 1.0 length, as hosts ask first)."""
    block = bytearray(host.control(0xa1, 0x81, 0x100, 1, 26))
    assert len(block) == 26, block.hex()
    block[3] = frame
    host.control(0x21, 0x01, 0x100, 1, data=bytes(block))
    block = host.control(0xa1, 0x81, 0x100, 1, 26)
    assert block[2] == 1 and block[3] == frame, block.hex()
    return block


def commit(host, frame):
    """PROBE, then COMMIT: the stream starts at this frame size."""
    block = probe(host, frame)
    host.control(0x21, 0x01, 0x200, 1, data=bytes(block))
    return block


def stop(host):
    """CLEAR_FEATURE(ENDPOINT_HALT) on the video endpoint."""
    host.control(0x02, 0x01, 0, VIDEO_IN)


def halt(host, endpoint=VIDEO_IN):
    """SET_FEATURE(ENDPOINT_HALT) on an endpoint."""
    host.control(0x02, 0x03, 0, endpoint)


def status(host, recipient, index):
    """GET_STATUS of the device (recipient 0), an interface (1) or an endpoint (2): the two status bytes as hex,
    or 'refused'."""
    return optional(host, 0x80 | recipient, 0x00, 0, index, 2)


def token(host, instructions=PACKET_INSTRUCTIONS):
    """What the video endpoint answers the host's IN token: a packet, 'Stall' when the endpoint is halted, or None
    when the camera keeps answering NAK for `instructions`."""
    saved, host.limit = host.limit, instructions
    try:
        return host.transaction(physical_endpoint(VIDEO_IN), retries=1 << 40)
    except TimeoutError:
        return None
    finally:
        host.limit = saved


def packet(host, instructions=PACKET_INSTRUCTIONS):
    """One packet from the video endpoint, or None when the camera keeps answering NAK for `instructions`."""
    data = token(host, instructions)
    assert data is None or isinstance(data, bytes), data
    return data


def payload(host, max_packet, first=FIRST_PACKET_INSTRUCTIONS):
    """One bulk payload: packets until a short one."""
    data, limit = b'', first
    while True:
        chunk = packet(host, limit)
        assert chunk is not None, f'the video endpoint stopped answering after {len(data)} bytes'
        data, limit = data + chunk, PACKET_INSTRUCTIONS
        if len(chunk) < max_packet:
            return data


def frame_of(data, max_packet, expected_fid=None):
    """Check one payload and return (frame ID bit, JPEG bytes): the 2-byte header with end-of-frame set, then
    one JPEG from its start marker to its end marker. A payload whose length would be a whole number of
    packets carries one pad byte after the end marker, so the transfer still ends with a short packet."""
    assert len(data) > 2 and data[0] == 2 and data[1] & 0xfe == 0x82, data[:2].hex()
    fid = data[1] & 1
    assert expected_fid is None or fid == expected_fid, (fid, expected_fid)
    body = data[2:]
    assert body[:2] == b'\xff\xd8', body[:4].hex()
    if body[-2:] != b'\xff\xd9':
        assert body[-3:] == b'\xff\xd9\x00' and len(data) % max_packet == 1, (body[-4:].hex(), len(data))
        body = body[:-1]
    return fid, body


def picture_size(jpeg):
    """Decode the JPEG completely and return (width, height)."""
    from PIL import Image
    image = Image.open(io.BytesIO(jpeg))
    image.load()
    return image.size


# Camera state

def mod_symbol(camera, source, name):
    """The address of a file-local symbol of the mods' link: `name` as `source` (a file name) defines it. Several
    files of the link use the same short names, so the file is part of the identity."""
    from elftools.elf.elffile import ELFFile
    cache = camera.__dict__.setdefault('_usb_webcam_symbols', {})
    if not cache:
        with open(camera.inventory.build / 'mods.elf', 'rb') as handle:
            current = None
            for symbol in ELFFile(handle).get_section_by_name('.symtab').iter_symbols():
                if symbol['st_info']['type'] == 'STT_FILE':
                    current = symbol.name
                elif symbol.name and symbol['st_info']['type'] in ('STT_FUNC', 'STT_OBJECT'):
                    cache.setdefault((current, symbol.name), symbol['st_value'])
    return cache[source, name]


def mod_bytes(camera, source, name, size=1):
    return camera.read(mod_symbol(camera, source, name), size)


def mod_state(camera):
    """The mod's own state: the row, what it remembers of USB debugging, whether the connection is the video
    function's (lib/usb-function's `active()`: its claim stands and this is a tether connection), the stream
    and the live view order."""
    byte = lambda source, name: mod_bytes(camera, source, name)[0]
    live = mod_bytes(camera, 'live_frames.c', 'live', 5)
    return dict(row=struct.unpack('<i', mod_bytes(camera, 'webcam.c', 'usb_webcam_row', 4))[0],
                debug_value=byte('webcam.c', 'debug_value'), debug_cleared=byte('webcam.c', 'debug_cleared'),
                claimed=function_mode(camera) == MODE_TETHER and
                struct.unpack('<I', mod_bytes(camera, 'function.c', 'function', 4))[0] != 0,
                streaming=byte('webcam.c', 'streaming'), loaded=byte('webcam.c', 'loaded'),
                busy=byte('webcam.c', 'busy'), live=LIVE_STATES[live[0]], live_want=live[1])


LIVE_STATES = ('IDLE', 'SIZE', 'STARTING', 'TAKING', 'WAITING', 'FETCHING', 'LENT', 'DISCARDING', 'STOPPING',
               'RETURNING', 'REFUSED')     # live_frames.c `enum state`


def loaded_frame(camera):
    """The frame in the mod's packetizer (webcam.c `pump`, lib/uvc `struct uvc_pump`): the bytes of every memory
    chunk the camera lent, read from camera memory, and the chunk list."""
    pump = mod_bytes(camera, 'webcam.c', 'pump', 100)
    pointers, lengths, count = struct.unpack_from('<10I', pump, 0), struct.unpack_from('<10I', pump, 40), pump[80]
    chunks = [(pointers[i], lengths[i]) for i in range(count)]
    return b''.join(camera.read(address, size) for address, size in chunks), chunks


def priority(camera):
    """Who controls the camera: stock's ui_pc_control_mode byte."""
    return camera.read(camera.stock_address('ui_pc_control_mode'), 1)[0]


def function_mode(camera):
    return camera.read(camera.stock_address('usb_function_mode'), 1)[0]


def set_debugging(camera, guide, value):
    """Write stock's USB debugging configuration value in RAM, as the debug gate card does on the camera."""
    location = camera.catalog.configuration_location
    base = camera.word(location['address']) if location['kind'] == 'pointer' else location['address']
    with guide.fixture(f'USB debugging configuration value 0xF7 = {value} in RAM, as the debug gate card writes it'):
        camera.board.write_memory(base + USB_DEBUGGING, bytes([value]))
    assert camera.configuration_byte(USB_DEBUGGING) == value


class Evidence(dict):
    """What a guide measured, written beside its report as usb-webcam.json each time an entry is set. (The saved
    guide report keeps only the fields its own readers use.)"""

    def __init__(self, camera):
        super().__init__()
        self.path = camera.output / 'usb-webcam.json'

    def __setitem__(self, key, value):
        super().__setitem__(key, value)
        self.save()

    def save(self):
        self.path.write_text(json.dumps(self, indent=1) + '\n')


# Instruction points

class Points:
    """A guide's instruction points beside the adapter's own (its menu commit observer). A handler reads or
    changes CPU registers at one address; execution continues."""

    def __init__(self, camera):
        self.camera, self.board = camera, camera.board
        self.handlers, self.counts, self.totals = {}, {}, {}
        self.previous = self.board.instruction_observer
        commits = getattr(camera, 'mod_commits', None)
        self.kept = [] if commits is None or self.previous is None else [commits.entry]
        self.board.instruction_observer = self._observe

    def _arm(self):
        for core in range(len(self.board.cpus)):
            self.board.instruction_points(core, self.kept + sorted(self.handlers))

    def _observe(self, cpu, core, pc):
        handler = self.handlers.get(pc & ~1)
        if handler is None:
            return self.previous(cpu, core, pc)
        return handler(cpu, core, pc)

    def add(self, handlers):
        self.handlers.update({address & ~1: handler for address, handler in handlers.items()})
        self._arm()

    def remove(self, addresses):
        for address in addresses:
            del self.handlers[address & ~1]
        self._arm()

    def count(self, names):
        """Count every entry of the named mod functions ((source file, name) pairs)."""
        def counter(key):
            def handler(cpu, core, pc):
                self.counts[key] += 1
                self.totals[key] += 1
            return handler
        for source, name in names:
            self.counts[f'{source}:{name}'] = self.totals[f'{source}:{name}'] = 0
        self.add({mod_symbol(self.camera, source, name): counter(f'{source}:{name}') for source, name in names})

    def taken(self):
        """The counts since the last call."""
        seen = dict(self.counts)
        for key in self.counts:
            self.counts[key] = 0
        return seen


# The hook routines of lib/usb-function's provider, one per stock site, and the routines of the function a
# claimed connection runs.
HOOKS = tuple(('function.c', name) for name in (
    'class_driver_get', 'protocol_get', 'device_build', 'configuration_build', 'string_build', 'qualifier_build',
    'other_speed_build', 'get_status', 'clear_feature', 'set_feature', 'get_interface', 'set_interface'))
FUNCTION = (('webcam.c', 'claim'), ('function.c', 'protocol_open'), ('function.c', 'class_setup'),
            ('function.c', 'class_in_done'), ('webcam.c', 'data_received'), ('webcam.c', 'frame_ready'),
            ('webcam.c', 'stream_stop'), ('live_frames.c', 'step'), ('frames.c', 'object'))


def hook_sites(camera):
    """The stock sites the image changed for the provider's hooks, from the build manifest, each read back from
    camera memory: {name: (site, word in memory, word the build wrote)}."""
    sites = {}
    for word in camera.inventory.manifest['words']:
        if word['kind'] == 'bl' and word['symbol'].startswith(('usb_get_descriptor_', 'usb_function_')):
            name = word['name']
        elif word['kind'] == 'word' and 'usb_standard_request_table' in word['name']:
            name = word['name'].rsplit('REQUEST_', 1)[1].lower()
        else:
            continue
        site = int(word['address'], 16)
        sites[name] = (site, camera.u32(site), int(word['new'], 16))
    return sites


class ConnectionMode:
    """What stock reads as its PC CONNECTION MODE setting (id 0x1a8) while `value` is not None."""
    CARD_READER, TETHER_AUTO = 0, 2

    def __init__(self, value):
        self.value = value


def connection_mode(camera, guide, points, getter, value=ConnectionMode.TETHER_AUTO):
    """Make stock read its PC CONNECTION MODE setting as `value`: 2 is USB TETHER SHOOTING AUTO. The emulated
    camera's settings have the card reader there (0), and a guide changes no stock setting: the value is put in
    the result of the settings getter (`getter`, stock's setp_get) on the emulator's side, as the stock menu
    choice would make it read. Returns the mode; set its `value` to change what later reads see, None for the
    camera's own setting (with the USB WEBCAM row ON that is what lib/usb-function answers: the fixture's point
    is after the getter's call, which the image hooks)."""
    from fujimod.emulator import registers
    # push {r11, lr}; add r11, sp, #4; bl body; pop {r11, pc}
    words = struct.unpack('<4I', camera.read(getter, 16))
    assert words[0] == 0xe92d4800 and words[3] == 0xe8bd8800, [hex(word) for word in words]
    mode, pending = ConnectionMode(value), set()

    def enter(cpu, core, pc):
        if cpu.reg_read(registers.R0) == 0x1a8:
            pending.add(cpu.reg_read(registers.SP) - 8)

    def leave(cpu, core, pc):
        stack = cpu.reg_read(registers.SP)
        if stack in pending:
            pending.discard(stack)
            if mode.value is not None:
                cpu.reg_write(registers.R0, mode.value)

    with guide.fixture('Stock setting PC CONNECTION MODE (id 0x1a8) read as USB TETHER SHOOTING AUTO (2) where the '
                       'guide says so, set in the settings getter\'s result on the emulator side; no camera memory '
                       'is changed'):
        points.add({getter: enter, getter + 12: leave})
    return mode
