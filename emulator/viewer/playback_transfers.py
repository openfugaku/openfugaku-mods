"""Passive EXR II playback receipts from current Rust JPEG and warp transfers.

Stock instruction probes pause the runtime after START and before completion
acknowledgment. Only this host observer retains receipts; neither device keeps
an observation history. No image is decoded or resampled here. Each body
supplies its located probe sites.
"""
from io import BytesIO
from contextlib import contextmanager
from dataclasses import asdict
import json
import struct
from types import SimpleNamespace

from PIL import Image

ROLES = ('decode_start', 'decode_refill', 'warp_start', 'decode_complete', 'warp_complete')


def _warp_source_bytes(registers, geometry):
    """Source window read by the native centered scaler's latched request."""
    shift = geometry['mode']
    sw, sh, pitch = geometry['source_width'], geometry['source_height'], geometry['source_pitch']
    width, height = geometry['width'], geometry['height']
    limits = (registers[0x50 // 4] & 0xffff, registers[0x50 // 4] >> 16)
    scales = (registers[0x38 // 4] & 0xffff, registers[0x3c // 4] & 0xffff)
    if (shift not in (0, 1, 2) or min(sw, sh, pitch, width, height) <= 0
            or limits[0] >= sw or limits[1] >= sh):
        raise ValueError('Invalid native warp source geometry')
    ends = []
    for count, limit, scale in zip((width, height), limits, scales):
        span = (count - 1) * scale * (1 << shift)
        center = limit * 4096
        if span > center:
            raise ValueError('Native warp source span exceeds its limit')
        ends.append(((center + span) >> (13 + shift)) << shift)
    x, y = ends
    return max(pitch * sh, y * pitch + (x // 2) * 4 + 4)


class StillStarts(list):
    """Still processor START observations, one per still pass."""

    def __init__(self, board):
        super().__init__()
        self.board = board

    def reached(self, count):
        """Whether `count` STARTs were observed, as a wait predicate.

        The START probe records without ending a run window, and the X70
        shows no live view during a burst, so nothing else wakes a wait
        between frames. Reading the still processor's state makes the wait
        wake when the device takes its next START command."""
        self.board.native.device_state_values('exr2-isp-still-processor')
        return len(self) >= count


@contextmanager
def capture_commands(camera, *, start_probe=None, encoder_probe=None, on_start=None):
    """Retain actual still command writes, including a refused transaction."""
    from tools.emulator.prepare.exr2 import BusAddress, BusRecordLimit, MmioWindow
    board = camera.board
    observations, encodes = StillStarts(board), []
    probes = {probe['address']: probe['word']
              for probe in (start_probe, encoder_probe) if probe is not None}
    observer = board.instruction_observer if probes else None
    shared = observer is not None
    if probes:
        if (shared and observer != getattr(camera, '_breakpoint', None)) or any(
                int.from_bytes(board.read_memory(address, 4, 0), 'little') != word
                for address, word in probes.items()):
            raise ValueError('Capture START observation requires verified instructions and an owned observer')
        def observe(cpu, core, pc):
            if encoder_probe is not None and pc == encoder_probe['address']:
                encoder, = json.loads(board.native.device_state_values('exr2-jpeg-encoder'))
                warp = None
                if encoder['r'][0x120//4] == 2:
                    state, = json.loads(board.native.device_state_values('exr2-isp-warp'))
                    warp = {hex(0xfff65000+offset): state['r'][offset//4] for offset in
                            (4, 0x10, 0x14, 0x18, 0x24, 0x28, 0x30, 0x34, 0x38, 0x3c,
                             0x40, 0x44, 0x48, 0x4c, 0x50, 0x54)}
                # Still processing pipelines ahead of compression in Film BKT.
                # Join the encoder's actual input allocation to the latest
                # matching still output, rather than the latest START overall.
                source = ((warp['0xfff65010'] if warp is not None else encoder['r'][0x100//4])
                          & 0x3fffffff)
                still_index = next((index for index in range(len(observations)-1, -1, -1)
                    if (observations[index]['0xfff40058'] & 0x3fffffff) <= source <
                       (observations[index]['0xfff40058'] & 0x3fffffff) +
                       2 * observations[index]['0xfff40048'] *
                       (observations[index]['0xfff40038'] & 65535)), None)
                encodes.append(dict(instructions=board.instructions, still_index=still_index,
                    encoder={hex(0xfff62000+offset): encoder['r'][offset//4]
                             for offset in (0x44, 0x100, 0x120)},
                    warp=warp))
                return
            if start_probe is None or pc != start_probe['address']:
                raise RuntimeError('Unexpected capture START instruction event')
            state, = json.loads(board.native.device_state_values('exr2-isp-still-processor'))
            observations.append({hex(0xfff30000+index*4): value for index, value in enumerate(state['r'])})
            if on_start is not None:
                on_start()
        if shared:
            callbacks = {}
            added = set(probes) - camera._probes.keys()
            previous_paused = getattr(camera, '_paused_probe_points', None)
            for address in probes:
                callback = lambda cpu, address=address: observe(cpu, None, address)
                camera._probes.setdefault(address, []).append(callback)
                callbacks[address] = callback
            if previous_paused is not None:
                # Session allocations and other retained observers reinstall
                # their paused set when they record an event. Capture probes
                # must join that set or the next refresh removes them.
                camera._paused_probe_points = tuple(
                    sorted(set(previous_paused) | set(probes)))
                points = list(camera._paused_probe_points)
            else:
                points = sorted(camera._probes)
        else:
            previous_paused = None
            board.instruction_observer = observe
            points = sorted(probes)
        for core in (0, 1):
            board.native.instruction_points(core, points)
    camera.board.begin_mmio_watch((MmioWindow(BusAddress(0xfff40004),
        BusAddress(0xfff40008)),), limit=BusRecordLimit(4096))
    try:
        yield observations
    finally:
        if probes:
            if shared:
                for address, callback in callbacks.items():
                    camera._probes[address].remove(callback)
                    if address in added and not camera._probes[address]:
                        del camera._probes[address]
                if previous_paused is not None:
                    camera._paused_probe_points = previous_paused
                    points = list(previous_paused)
                else:
                    points = sorted(camera._probes)
            else:
                board.instruction_observer = observer
                points = []
            for core in (0, 1):
                board.native.instruction_points(core, points)
        if start_probe is not None:
            camera.guide.report.setdefault('capture_still_starts', []).append(observations)
        if encoder_probe is not None:
            camera.guide.report.setdefault('capture_jpeg_starts', []).append(encodes)
        rows = [dict(asdict(row), operation=row.operation.value)
                for row in camera.board.end_mmio_watch()]
        camera.guide.report.setdefault('capture_commands', []).append(rows)
        states = json.loads(camera.board.native.device_state_values('exr2-isp-still-processor'))
        camera.guide.report.setdefault('capture_still_registers', []).append(
            [{hex(0xfff30000+index*4): value for index, value in enumerate(state['r'])
              if value} for state in states])


class PlaybackTransfers:
    """``probes`` maps each role to its located stock instruction address and word."""
    def __init__(self, board, probes):
        self.board = board
        self.probes = {row['address']: (row['word'], role) for role, row in probes.items()}
        if set(role for _, role in self.probes.values()) != set(ROLES) or len(self.probes) != len(ROLES):
            raise ValueError('Playback observation requires one probe per transfer role')
        self.decoder = SimpleNamespace(pending=None, operations=[])
        self.resize = SimpleNamespace(pending=None, operations=[], last=None)
        self.added_probes = set()

    def arm(self, probes):
        for address, (expected, _) in self.probes.items():
            actual, = struct.unpack('<I', self.board.read_memory(address, 4, 0))
            if actual != expected:
                raise ValueError(f'Playback observation instruction differs at {address:#x}')
            if address not in probes:
                probes[address] = []
                self.added_probes.add(address)

    def disarm(self, probes):
        """Release this observer's instruction points, preserving other owners."""
        for address in self.added_probes:
            if not probes[address]:
                del probes[address]
        self.added_probes.clear()

    def hit(self, address):
        probe = self.probes.get(address)
        if probe:
            getattr(self, probe[1])()

    def state(self, kind):
        states = json.loads(self.board.native.device_states(kind))
        if len(states) != 1:
            raise RuntimeError(f'Playback requires one Rust {kind} device')
        return states[0]

    def read(self, address, count):
        # Verified START/completion instruction points already provide the wait
        # dependencies. Raster stores must not wake host observation per pixel.
        return bytes(self.board.inspect_memory(address & 0x3fffffff, count, 0))

    def decode_start(self, refill=False):
        registers, dma, pending, waiting_input = self.state('exr2-jpeg-decoder')
        previous=self.decoder.pending
        if refill and (previous is None or not previous.get('streaming')):
            raise RuntimeError('Native JPEG refill has no observed streamed START')
        source=previous['source'] if refill else registers[0x10c//4]
        started=previous['started_tick'] if refill else self.board.virtual_ticks
        if isinstance(pending, dict) and 'Input' in pending and waiting_input:
            self.decoder.pending = dict(streaming=True, started_tick=started,source=source)
            return
        if not isinstance(pending, dict) or 'Decode' not in pending or dma['deadline'] is None:
            raise RuntimeError('Stock JPEG START has no native decode transfer')
        encoded=(self.board.native.device_buffer('exr2-jpeg-decoder','encoded-input')
                 if refill else self.read(source,registers[0x110//4]))
        self.decoder.pending=self.decode_receipt(registers,dma,encoded,source,started,dma['deadline'])

    def decode_refill(self):
        self.decode_start(refill=True)

    def decode_receipt(self, registers, dma, encoded, source, started_tick, deadline):
        # Header dimensions only; the Rust device supplies every output pixel.
        header_stream = b'\xff\xd8' + encoded[2:]
        # The device's reserved zero prefixes: 16 bytes from encoder DMA, 20
        # from a RAF preview read at the 32-byte aligned offset below its SOI.
        reserved = next((length for length in (20, 16) if header_stream[2:2+length] == bytes(length)
                         and header_stream[2+length:3+length] == b'\xff'), 0)
        if reserved:
            header_stream = header_stream[:2] + header_stream[2+reserved:]
        with Image.open(BytesIO(header_stream)) as header:
            width, height = (dimension >> registers[0xa0//4] for dimension in header.size)
        pixels = self.board.native.device_buffer('exr2-jpeg-decoder', 'dma-output')
        pitch = dma['raster']['pitch']
        return dict(source=source, destination=registers[0x100//4],
            source_bytes=len(encoded), reserved_prefix_bytes=reserved,
            width=width, height=height, downsample=registers[0xa0//4],
            pitch=pitch, output_bytes=len(pixels),
            started_tick=started_tick, due_tick=deadline)

    def decode_complete(self):
        receipt = self.decoder.pending
        if receipt is None:
            return  # Stock also acknowledges reset and other status bits.
        registers, dma, pending, waiting_input = self.state('exr2-jpeg-decoder')
        if pending is not None or not registers[1] & 0x10 or dma['deadline'] is not None:
            return
        if receipt.get('streaming'):
            raise RuntimeError('Completed streamed JPEG has no observed final refill transfer')
        if self.board.virtual_ticks < receipt['due_tick']:
            raise RuntimeError('Native JPEG completed before its DMA deadline')
        self.decoder.operations.append(dict(receipt, completed_tick=receipt['due_tick']))
        del self.decoder.operations[:-16]
        self.decoder.pending = None

    def warp_start(self):
        r, dma, _, _ = self.state('exr2-isp-warp')
        if r[1] == 0x40:
            return  # JPEG encoding owns streamed output; playback uses RAM DMA.
        if dma['deadline'] is None:
            raise RuntimeError('Stock warp START has no native DMA transfer')
        g = dict(source=r[0x10//4], source_width=r[0x18//4] & 65535,
            source_height=r[0x18//4] >> 16, source_pitch=r[0x14//4]*2,
            destination=dma['raster']['address'], width=dma['raster']['width'],
            height=dma['raster']['height'], pitch=dma['raster']['pitch'], mode=r[0x34//4])
        g['source_bytes'] = _warp_source_bytes(r, g)
        pixels = self.board.native.device_buffer('exr2-isp-warp', 'dma-output')
        self.resize.pending = dict(kind='dma', geometry=g,
            started_tick=self.board.virtual_ticks, due_tick=dma['deadline'])
        # INFO can reuse the decoder allocation after this scaler has latched
        # it. Seal the exact completed allocation now, alongside its sampled
        # dependencies, so later RAM reuse cannot erase the display ancestry.
        for decoded in reversed(self.decoder.operations):
            start = decoded['destination'] & 0x3fffffff
            source = g['source'] & 0x3fffffff
            if (decoded['completed_tick'] > self.board.virtual_ticks
                    or decoded['pitch'] != g['source_pitch']
                    or not start <= source < source + g['source_bytes'] <= start + decoded['output_bytes']):
                continue
            self.resize.pending['source_completion'] = dict(decoded, packing='yycbcr',
                observed_tick=self.board.virtual_ticks)
            break
        if 'source_completion' not in self.resize.pending and g['source_pitch'] >= g['source_width'] * 2:
            # A later scale can consume the full letterboxed framebuffer,
            # whose base precedes the earlier photo DMA's rectangle. Observe
            # the borders before this request latches the source.
            from tools.walkthroughs.decoded_display import _display_rectangle
            canvas = dict(source=hex(g['source']), width=g['source_width'],
                          height=g['source_height'], stride=g['source_pitch'])
            if g['source_bytes'] <= g['source_pitch'] * g['source_height']:
                for previous in reversed(self.resize.operations):
                    if (previous['kind'] != 'dma' or previous['completed_tick'] > self.board.virtual_ticks
                            or previous['geometry']['pitch'] != g['source_pitch']):
                        continue
                    rectangle = _display_rectangle(self.board, previous['geometry'], canvas)
                    if rectangle is not None:
                        self.resize.pending['source_canvas'] = dict(
                            producer_started_tick=previous['started_tick'],
                            producer_destination=previous['geometry']['destination'],
                            source=g['source'], source_bytes=g['source_bytes'],
                            observed_tick=self.board.virtual_ticks, rectangle=rectangle)
                        break

    def warp_complete(self):
        receipt = self.resize.pending
        if receipt is None:
            return
        r, dma, _, _ = self.state('exr2-isp-warp')
        if dma['deadline'] is not None or not r[0x144//4] & 0x20:
            return
        if self.board.virtual_ticks < receipt['due_tick']:
            raise RuntimeError('Native warp completed before its DMA deadline')
        g = receipt['geometry']
        self.resize.last = dict(receipt, completed_tick=receipt['due_tick'])
        self.resize.operations.append(self.resize.last)
        del self.resize.operations[:-32]
        self.resize.pending = None
