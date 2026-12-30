"""Tone-curve registry reader for the X-T3 5.11 firmware.

The registry is an array of 0x4c-byte records starting at REGISTRY_ADDRESS and
counted by the word at COUNT_ADDRESS. Each record is
    u32 id | u8 segments[10] | u16 knots[31]
The lookup (0x10641f0) scans for the id and falls back to record 0 in the
wrapper (0x10643bc), which copies the 10 header bytes and the 31 knots to the
caller (film_curve_select 0x1d7bfac passes header at out+0xba and knots at out).
The header is the base-2 logarithm of each of the 10 cubic Bezier segment widths
over the tone input, so the 31 knots are 1 + 3 * 10 control points (14-bit
output, 0..0x3fff).
"""
from dataclasses import dataclass
from pathlib import Path
import struct

ROOT = Path(__file__).resolve().parents[5]

REGISTRY_ADDRESS = 0x14eb680
COUNT_ADDRESS = 0x14f235c
RECORD_SIZE = 0x4c
SEGMENT_COUNT = 10
KNOT_COUNT = 31
KNOT_MAX = 0x3fff


@dataclass(frozen=True)
class Curve:
    id: int
    segments: tuple
    knots: tuple

    def evaluate(self, x):
        """Output (0..0x3fff scale) for x in 0..1 over the segment widths 2**e."""
        widths = [2**e for e in self.segments]
        total, start = sum(widths), 0
        x *= total
        for i, width in enumerate(widths):
            if x < start + width or i == len(widths) - 1:
                t = (x - start) / width
                u = 1 - t
                p = self.knots[3*i:3*i+4]
                return u**3*p[0] + 3*u*u*t*p[1] + 3*u*t*t*p[2] + t**3*p[3]
            start += width


def parse_record(data):
    """Curve from one 0x4c-byte record."""
    if len(data) != RECORD_SIZE:
        raise ValueError(f'curve record needs {RECORD_SIZE} bytes, got {len(data)}')
    return Curve(struct.unpack_from('<I', data)[0], tuple(data[4:4+SEGMENT_COUNT]),
                 struct.unpack_from(f'<{KNOT_COUNT}H', data, 4+SEGMENT_COUNT))


def read_registry(read):
    """All curves, from read(address, size) -> bytes over the firmware image."""
    count = struct.unpack('<I', read(COUNT_ADDRESS, 4))[0]
    return [parse_record(read(REGISTRY_ADDRESS + i*RECORD_SIZE, RECORD_SIZE)) for i in range(count)]


def lookup(curves, curve_id):
    """Stock lookup: the first matching id, else record 0 (wrapper 0x10643bc)."""
    for curve in curves:
        if curve.id == curve_id:
            return curve
    return curves[0]


def firmware_reader(firmware_id='xt3-511'):
    """read(address, size) over the registered firmware's mapped sections."""
    from tools import firmware_registry
    regions = firmware_registry.regions(firmware_registry.load(firmware_id))

    def read(address, size):
        for base, data in regions:
            if base <= address and address + size <= base + len(data):
                return data[address-base:address-base+size]
        raise KeyError(hex(address))
    return read


def main():
    import json
    curves = read_registry(firmware_reader())
    print(json.dumps([dict(id=c.id, segments=list(c.segments), knots=list(c.knots)) for c in curves]))


if __name__ == '__main__':
    main()
