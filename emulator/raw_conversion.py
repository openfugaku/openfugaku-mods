"""EXR II RAW-conversion configuration sink; no RAW DMA/status/IRQ law.

931A78/931AA8/931BF4 and the conversion/window setters write this bank.
Offsets are the recovered register fields and sixteen opaque table words
(reset writes ABAB sentinels; configuration uploads replace them).
Configuration is retained opaquely. Reads, unknown controls and accesses refuse;
enabling a configuration does not manufacture pixels or completion. The
separately selected post-ISP scene source owns modeled live-preview input.
"""
from .hardware import UnsupportedDevice
from .window_analysis_registers import BASE, OFFSETS

PROFILE = 'declared-raw-conversion-register-sink-without-dma-unmeasured'


class RawConversionRegisters:
    def __init__(self, board, *, profile):
        if profile != PROFILE:
            raise ValueError('RAW conversion register sink requires its explicit profile')
        self.board, self.profile = board, profile
        self.registers = {}
        self.writes = 0

    def contains(self, address, size):
        return BASE <= address and address + size <= BASE + 0x1000

    def mmio_ranges(self):
        return ((BASE,BASE + 0x1000),)

    def read(self, core, address, size):
        raise UnsupportedDevice('RAW conversion register read/status is not modeled')

    def write(self, core, address, size, value):
        offset = address - BASE
        if (core != 0 or size != 4 or offset not in OFFSETS or type(value) is not int
                or not 0 <= value <= 0xffffffff):
            raise UnsupportedDevice('RAW conversion write escapes its recovered CPU0 word registers')
        if (offset == 0 and value not in (0,1,0x10000)
                or offset == 4 and value & ~0x303
                or offset in (8,12) and value & ~0x1ff
                or offset == 0x1f8 and value & ~0x10000000):
            raise UnsupportedDevice('RAW conversion control value is not qualified')
        self.registers[offset] = value
        self.writes += 1

    def snapshot(self):
        return dict(profile=self.profile,registers=dict(self.registers),writes=self.writes,
                    limits=__doc__)
