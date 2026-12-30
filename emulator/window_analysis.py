"""Declared finite image-window analysis behind the EXR II register interface.

The grid, row dimensions, buffer addresses and eight-byte output count come
from the hardware registers. The numerical interpretation is deliberately
explicit: little-endian Y16, strongest minimum-axis gradient per window,
then local 3x3 SAD tracking. Result records are x/y uint16 and score uint32.
This surrogate layout, latency and silicon algorithm are unmeasured. Tuning
words and the other pyramid levels are retained but do not change this
surrogate's gradient kernel or local search. No software callback, task state
or firmware global is read.
"""
from copy import deepcopy
import struct

import numpy as np

from .hardware import UnsupportedDevice
from .irq_wiring import source_route
from .window_analysis_registers import BASE, OFFSETS

PROFILE = 'declared-y16-window-gradients-and-local-tracking-unmeasured'


def window_features(data, width, height, columns, rows, origin, window, step):
    plane = np.frombuffer(data, dtype='<u2').reshape(height, width).astype(np.int32)
    padded = np.pad(plane, 1, mode='edge')
    gx = np.abs(padded[1:-1,2:] - padded[1:-1,:-2])
    gy = np.abs(padded[2:,1:-1] - padded[:-2,1:-1])
    strength = np.minimum(gx, gy)
    result = bytearray()
    for row in range(rows):
        for column in range(columns):
            x, y = origin[0] + column * step[0], origin[1] + row * step[1]
            block = strength[y:y+window[1], x:x+window[0]]
            offset = int(block.argmax())
            dy, dx = divmod(offset, window[0])
            score = int(block[dy, dx])
            if score == 0:
                dx, dy = window[0] // 2, window[1] // 2
            result.extend(struct.pack('<HHI', x + dx, y + dy, score))
    return bytes(result)


def track_features(first, second, features, width, height, radius=2):
    previous = np.frombuffer(first, dtype='<u2').reshape(height, width).astype(np.int32)
    current = np.frombuffer(second, dtype='<u2').reshape(height, width).astype(np.int32)
    result = bytearray()
    for x, y, score in struct.iter_unpack('<HHI', features):
        if x >= width or y >= height:
            raise UnsupportedDevice('Window-analysis feature coordinate exceeds its image')
        if score == 0 or not (1 <= x < width-1 and 1 <= y < height-1):
            result.extend(struct.pack('<HHI', x, y, 0))
            continue
        patch = previous[y-1:y+2, x-1:x+2]
        candidates = []
        for dy in range(-radius, radius+1):
            for dx in range(-radius, radius+1):
                nx, ny = x+dx, y+dy
                if not (1 <= nx < width-1 and 1 <= ny < height-1):
                    continue
                error = int(np.abs(patch - current[ny-1:ny+2, nx-1:nx+2]).sum())
                candidates.append((error, abs(dx)+abs(dy), dy, dx))
        error, _, dy, dx = min(candidates)
        result.extend(struct.pack('<HHI', x+dx, y+dy, max(0, score-error//9)))
    return bytes(result)


class WindowAnalysisControl:
    native_dependencies = frozenset()
    BASE, IRQ = BASE, 0x46

    def __init__(self, board, *, profile, ticks_per_window):
        if profile != PROFILE or type(ticks_per_window) is not int or ticks_per_window < 1:
            raise ValueError('Window analysis requires a declared numerical law and positive window clock')
        self.board, self.profile, self.ticks_per_window = board, profile, ticks_per_window
        self.registers = dict.fromkeys(OFFSETS, 0)
        self.pending = None
        self.started = self.completed = self.canceled = 0
        self.last = None
        board.record('Image-window analysis part selected', profile=profile, base=hex(BASE), irq=self.IRQ,
            ticks_per_window=ticks_per_window, limits=__doc__)

    def contains(self, address, size):
        return BASE <= address and address + size <= BASE + 0x1000

    def mmio_ranges(self):
        return ((BASE, BASE + 0x1000),)

    def _offset(self, core, address, size):
        offset = address - BASE
        if core not in (0, 1) or size != 4 or offset not in self.registers:
            raise UnsupportedDevice('Image-window access escapes the declared word registers')
        return offset

    def read(self, core, address, size):
        offset = self._offset(core, address, size)
        if offset != 0:
            raise UnsupportedDevice('Image-window configuration/status getter is unmodeled')
        return self.registers[0]

    def write(self, core, address, size, value):
        offset = self._offset(core, address, size)
        if type(value) is not int or not 0 <= value <= 0xffffffff:
            raise UnsupportedDevice('Image-window registers require unsigned words')
        if offset == 0 and value in (0, 0x10000):
            if self.pending is not None:
                self.canceled += 1
                self.pending = None
            self.registers[0] = value
            return
        if self.pending is not None:
            raise UnsupportedDevice('Image-window request changed while its finite operation is active')
        if offset == 0:
            if value != 1:
                raise UnsupportedDevice('Unknown image-window control')
            self._start(core)
        else:
            self.registers[offset] = value

    def _memory(self, address, size, core):
        from .virtual_source import ram_span
        ram_span(address, size)
        if address & 7 or size < 1 or size > 8 * 1024 * 1024:
            raise UnsupportedDevice('Image-window DMA span is outside its aligned bounded domain')
        return bytes(self.board.read_memory(address, size, cpu_id=core))

    def _start(self, core):
        r = self.registers
        kind, mode = r[4] & 3, r[4] >> 8 & 3
        if (r[4] & ~0x303 or kind not in (1, 2) or mode != 2
                or r[0x1f8] != 0x10000000 or r[0x104] != 1 or r[0x184] != 0x10001):
            raise UnsupportedDevice('Image-window start lacks its declared mode and two armed DMA channels')
        width, height = (r[0x50] >> 16 & 0x1fff) + 1, (r[0x50] & 0x1fff) + 1
        count = (r[0x9c] & 0x7ff) + 1
        output_bytes = (r[0x1a8] >> 2) & 0x3ffffff
        if not (3 <= width <= 2048 and 3 <= height <= 2048 and output_bytes == count * 8):
            raise UnsupportedDevice('Image-window dimensions or output DMA count are unsupported')
        source = self._memory(r[0x10], width * height * 2, core)
        if kind == 1:
            columns, rows = (r[0x60] >> 16 & 0x3f) + 1, (r[0x60] & 0x3f) + 1
            origin = (r[0x64] >> 16 & 0x1fff, r[0x64] & 0x1fff)
            window = ((r[0x68] >> 16 & 0xff) + 1, (r[0x68] & 0xff) + 1)
            step = ((r[0x6c] >> 16 & 0xfff) + 1, (r[0x6c] & 0xfff) + 1)
            if (columns * rows != count or origin[0] + (columns-1)*step[0] + window[0] > width
                    or origin[1] + (rows-1)*step[1] + window[1] > height):
                raise UnsupportedDevice('Image-window grid exceeds its declared source raster')
            output = window_features(source, width, height, columns, rows, origin, window, step)
            destination = r[0x48]
        else:
            second = self._memory(r[0x2c], width * height * 2, core)
            features = self._memory(r[0x48], output_bytes, core)
            output = track_features(source, second, features, width, height)
            destination = r[0x4c]
        self._memory(destination, output_bytes, core)
        route = source_route(self.board, self.IRQ)
        now = self.board.virtual_ticks
        self.pending = dict(cpu=core, kind=kind, destination=destination, output=output,
            output_bytes=output_bytes, count=count, registers=dict(r),
            started=now, due=now + count * self.ticks_per_window, route=route)
        self.registers[0] = 1
        self.started += 1
        self.board.record('Image-window finite operation started', kind=kind, count=count,
            due=self.pending['due'], profile=self.profile)

    def next_event_tick(self, now):
        return None if self.pending is None else self.pending['due']

    def tick(self, board):
        request = self.pending
        if request is None or board.virtual_ticks < request['due']:
            return False
        if any(cpu != request['route']['cpu'] and bank.enabled & (1 << self.IRQ)
               for cpu, bank in enumerate(board.interrupts.banks)):
            raise UnsupportedDevice('Image-window IRQ gained a competing owner')
        board.write_memory(request['destination'], request['output'], cpu_id=request['cpu'])
        self.registers[0] = 0x10000
        self.pending = None
        self.completed += 1
        self.last = {k:deepcopy(v) for k,v in request.items() if k != 'output'}
        self.last['completed'] = request['due']
        board.queue_irq(request['route']['cpu'], self.IRQ)
        board.record('Image-window result DMA completed', count=request['count'],
            output_bytes=request['output_bytes'], profile=self.profile,
            effective_tick=request['due'])
        return True

    def snapshot(self):
        return dict(profile=self.profile, registers=dict(self.registers), ticks_per_window=self.ticks_per_window,
            started=self.started, completed=self.completed, canceled=self.canceled, last=deepcopy(self.last),
            pending=None if self.pending is None else
                {k:deepcopy(v) for k,v in self.pending.items() if k != 'output'}, limits=__doc__)
