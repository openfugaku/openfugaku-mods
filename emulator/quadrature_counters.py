"""EXR II channels0/1 clocked by a lens quadrature input, not guest time.

X100T stock 91f79c/91f9c4 programs these modes. This controller consumes
external two-bit phase transitions; GPIO wiring and motor scale belong to
the attached lens part. Other channels remain owned by PulseOutputs.
"""
from copy import deepcopy

from .hardware import UnsupportedDevice


class QuadratureCounters:
    native_dependencies = frozenset()
    BASE = 0xfffa9000

    def __init__(self, board, *, pulse_source):
        if pulse_source.board is not board:
            raise ValueError('Quadrature counter requires its attached pulse peer')
        self.board, self.pulses = board, pulse_source
        self.phase_position, self.anchor = 0, 0
        self.cycle_preload = 0
        self.registers = {}
        self.enabled = 0

    def input_phase(self, phase):
        if type(phase) is not int or phase not in range(4):
            raise UnsupportedDevice('Quadrature input requires a two-bit Gray phase')
        old = self.phase_position
        delta = (phase - old) % 4
        if delta == 2:
            raise UnsupportedDevice('Quadrature input skipped an electrical phase')
        self.phase_position += -1 if delta == 3 else delta
        if self.enabled & 1:
            self.registers[0xfffa9108] = (self.cycle_preload
                + abs(self.phase_position // 4 - self.anchor // 4)) & 0xffff
        # Channel1 observes selected quadrature A edges. Mode2089 compares
        # against its terminal count and reloads; threshold0 is one edge.
        if self.enabled & 2 and old != self.phase_position:
            self._clock_edge((3, 2, 0, 1)[old % 4] & 1, (3, 2, 0, 1)[phase] & 1)

    def _clock_edge(self, before, after):
        edge = self.registers.get(self.BASE + 0x14, 0) >> 8 & 15
        if before != after and (edge == 1 and after or edge == 2 and before):
            count = self.registers.get(0xfffa9208, 0) + 1
            if count > self.registers.get(0xfffa9210, 0):
                self.registers[0xfffa920c] = count
                count = 0
                self.board.queue_irq(0, 21)
            self.registers[0xfffa9208] = count

    def contains(self, address, size):
        return size == 4 and not address & 3 and (address in (self.BASE, self.BASE + 0x10, self.BASE + 0x14)
            or any(base <= address <= base + 0x10 for base in (0xfffa9100, 0xfffa9200)))

    def mmio_ranges(self):
        return ((self.BASE, self.BASE + 1), (self.BASE + 0x10, self.BASE + 0x15),
                (0xfffa9100, 0xfffa9111), (0xfffa9200, 0xfffa9211))

    def read(self, core, address, size):
        if not self.contains(address, size):
            raise UnsupportedDevice('Unknown quadrature counter read')
        if address == self.BASE:
            return self.pulses.enabled
        if address == self.BASE + 0x10:
            return (self.registers.get(address, 0) & 0xff
                    | self.pulses.registers.get(address, 0) & ~0xff)
        return self.registers.get(address, self.pulses.registers.get(address, 0))

    def write(self, core, address, size, value):
        if not self.contains(address, size) or type(value) is not int or not 0 <= value < 2**32:
            raise UnsupportedDevice('Quadrature counter requires aligned unsigned word writes')
        if address == self.BASE:
            mask, levels = value >> 16, value & 0xffff
            if levels & ~mask or mask & ~0xfff:
                raise UnsupportedDevice('Unknown quadrature enable mask')
            for channel, controls in ((0, (0x870c,)), (1, (0x2089, 0x208a))):
                bit = 1 << channel
                if mask & levels & bit and self.registers.get(0xfffa9100 + channel * 0x100) not in controls:
                    raise UnsupportedDevice('Quadrature input enabled without its declared counter mode')
            if mask & levels & 1 and not self.enabled & 1:
                self.anchor = self.phase_position
                self.cycle_preload = self.registers.get(0xfffa9108, 0)
            other = mask & ~3
            if other:
                self.pulses.write(core, address, size, other << 16 | levels & other)
            self.enabled = self.enabled & ~mask | levels & mask & 3
            self.pulses.enabled = self.pulses.enabled & ~3 | self.enabled
        elif address == self.BASE + 0x10:
            if value & 0xff not in (0, 0x10):
                raise UnsupportedDevice('Unknown quadrature capture-input routing')
            self.pulses.write(core, address, size, value & ~0xff)
            self.registers[address] = value
        elif address == self.BASE + 0x14:
            if value & ~0xf0f:
                raise UnsupportedDevice('Unknown quadrature clock-input selection')
            self.registers[address] = value
        else:
            base = address & ~0xff
            controls = (0, 0x870c) if base == 0xfffa9100 else (0, 0x2089, 0x208a)
            if address == base and value not in controls:
                raise UnsupportedDevice(f'Unsupported quadrature counter control {value:#x}')
            if address != base and value > 0xffff:
                raise UnsupportedDevice('Quadrature counter field exceeds 16 bits')
            self.registers[address] = value
            if address == 0xfffa9108:
                self.cycle_preload, self.anchor = value, self.phase_position

    def snapshot(self):
        return dict(name=type(self).__name__, phase_position=self.phase_position, anchor=self.anchor,
                    cycle_preload=self.cycle_preload, enabled=self.enabled, registers=deepcopy(self.registers))
