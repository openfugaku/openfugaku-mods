"""Assemble small ARM32 programs into firmware-image views for locator tests."""
import struct

from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM

from .firmware_image import FirmwareImage

REGISTERS = {**{f'r{n}': n for n in range(13)}, 'fp': 11, 'ip': 12, 'sp': 13, 'lr': 14, 'pc': 15}
CONDITIONS = dict(eq=0, ne=1, hs=2, lo=3, mi=4, pl=5, vs=6, vc=7, hi=8, ls=9, ge=10, lt=11, gt=12, le=13, al=14)


def _r(name):
    return REGISTERS[name]


class SyntheticImage(FirmwareImage):
    """One mapped region with explicit function body ranges; every unit is this view."""

    def __init__(self, firmware_id, base, data, spans):
        self.entry = {'id': firmware_id}
        self.arch, self.pointer_size, self.aliases, self.unit = 'arm32', 4, (0,), 'main'
        self.regions = [(base, bytes(data))]
        self.decoder = Cs(CS_ARCH_ARM, CS_MODE_ARM)
        self.decoder.detail = True
        self._function_ranges = tuple(sorted(spans))
        self._function_starts = tuple(span[0] for span in self._function_ranges)

    def in_unit(self, unit):
        return self


class Program:
    """Labels, functions and a few ARM encodings; ``image()`` resolves branch targets."""

    def __init__(self, base=0x10000):
        self.base, self.items, self.labels, self.spans = base, [], {}, []
        self._function = self._open = None

    @property
    def here(self):
        return self.base + 4 * len(self.items)

    def label(self, name):
        self.labels[name] = self.here

    def function(self, name):
        self.close()
        self.label(name)
        self._function = self._open = self.here

    def close(self):
        if self._open is not None and self._open != self.here:
            self.spans.append((self._open, self.here, self._function))
        self._open = None

    def emit(self, word):
        self.items.append(word)

    def table(self, *labels):
        """Data words outside the function body (an inline switch table)."""
        self.spans.append((self._open, self.here, self._function))
        for name in labels:
            self.items.append(lambda address, name=name: self.labels[name])
        self._open = self.here

    def mov(self, rd, value, cond='al'):
        if isinstance(value, str):
            self.emit(CONDITIONS[cond] << 28 | 0x01a00000 | _r(rd) << 12 | _r(value))
        else:
            assert 0 <= value < 256
            self.emit(CONDITIONS[cond] << 28 | 0x03a00000 | _r(rd) << 12 | value)

    def movw(self, rd, value):
        self.emit(0xe3000000 | (value >> 12) << 16 | _r(rd) << 12 | value & 0xfff)

    def cmp(self, rn, value):
        self.emit(0xe3500000 | _r(rn) << 16 | value)

    def sub(self, rd, rn, value):
        self.emit(0xe2400000 | _r(rn) << 16 | _r(rd) << 12 | value)

    def add(self, rd, rn, value):
        self.emit(0xe2800000 | _r(rn) << 16 | _r(rd) << 12 | value)

    def str_fp(self, rd, offset):
        """STR rd, [fp, #-offset]."""
        self.emit(0xe50b0000 | _r(rd) << 12 | offset)

    def ldr_fp(self, rd, offset):
        """LDR rd, [fp, #-offset]."""
        self.emit(0xe51b0000 | _r(rd) << 12 | offset)

    def push(self, *names):
        self.emit(0xe92d0000 | sum(1 << _r(name) for name in names))

    def pop(self, *names):
        self.emit(0xe8bd0000 | sum(1 << _r(name) for name in names))

    def bx_lr(self):
        self.emit(0xe12fff1e)

    def ldrls_pc(self, index):
        """LDRLS pc, [pc, index, LSL #2]."""
        self.emit(0x979ff100 | _r(index))

    def _branch(self, opcode, name, cond):
        def word(address):
            delta = (self.labels[name] - address - 8) >> 2
            return CONDITIONS[cond] << 28 | opcode | delta & 0xffffff
        self.emit(word)

    def b(self, name, cond='al'):
        self._branch(0x0a000000, name, cond)

    def bl(self, name):
        self._branch(0x0b000000, name, 'al')

    def image(self, firmware_id='synthetic'):
        self.close()
        words = [item(self.base + 4 * n) if callable(item) else item for n, item in enumerate(self.items)]
        return SyntheticImage(firmware_id, self.base, struct.pack(f'<{len(words)}I', *words), self.spans)
