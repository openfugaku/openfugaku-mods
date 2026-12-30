"""The matte's lanes with their ARM pixel loops (arch/arm32/lanes_loops.S), built by the X-Processor 4 compiler and run on an
emulated Cortex-A7: the bytes that one processor draws on random layouts, in half its instructions."""
import shlex
import struct
import subprocess
import tempfile
import unittest
from pathlib import Path

import numpy as np

from decomp.mods.lib.tests.arm_routine import ArmRoutine, BASE
from decomp.tools import build_cpu, build_toolchain

TAPS = Path(__file__).resolve().parents[1]
INSET = TAPS.parent
LIB = INSET.parents[1]
ROOT = LIB.parents[2]
CPU = build_cpu.PROFILES['xprocessor4']
ROOTS = ('plain_picture', 'lanes_picture', 'plain_bytes', 'FM_MatteLanes_bytes')
GUARD = b'\xa5' * 64


def build(directory):
    """The lanes unit, its loops and the fixture as the X-T4's mods are compiled: (code, name to address)."""
    from elftools.elf.elffile import ELFFile
    tools = build_toolchain.resolve(CPU.toolchain, ROOT, None)
    if not Path(tools.cc).is_file():
        raise unittest.SkipTest(f'{tools.root} unavailable')
    includes = [f'-I{directory / "include"}' for directory in (
        INSET, TAPS, LIB / 'capture-crop', LIB / 'row-crew', LIB / 'libc')]
    flags = [*shlex.split(CPU.flags), '-O2', '-std=gnu99', '-ffreestanding', '-fno-builtin', '-fno-common',
             '-ffunction-sections', '-fno-asynchronous-unwind-tables', '-Wall', '-Werror', '-DXP4_TARGET=1']
    objects = []
    for k, source in enumerate((
            TAPS / 'xp4/lanes.c', TAPS / 'arch/arm32/lanes_loops.S', TAPS / 'four_taps.c', INSET / 'inset.c',
            TAPS / 'tests/fixture/lanes_arm.c', LIB / 'libc/string.c', LIB / 'still-passes/xpp/uldivmod.c')):
        objects.append(str(directory / f'{k}.o'))
        subprocess.run([str(tools.cc), *flags, *includes, '-c', str(source), '-o', objects[-1]], check=True)
    elf = directory / 'lanes.elf'
    subprocess.run([str(tools.ld), f'-Ttext=0x{BASE:x}', '-e', '0', '--gc-sections',
                    *(word for name in ROOTS for word in ('-u', name)), '-o', str(elf), *objects], check=True)
    subprocess.run([str(tools.objcopy), '-O', 'binary', str(elf), str(directory / 'lanes.bin')], check=True)
    with elf.open('rb') as stream:
        symbols = {s.name: s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols() if s.name}
    return (directory / 'lanes.bin').read_bytes(), symbols


class LanesArm(ArmRoutine, unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with tempfile.TemporaryDirectory() as directory:
            cls.code, cls.symbols = build(Path(directory))

    def run_all(self, name, args, budget=200_000_000):
        result = self.h.call(self.symbols[name], args, max_instructions=budget, inject_interrupts=False)
        self.assertIsNone(result['failure'], result['failure'])
        self.assertTrue(result['returned'])
        return result['registers']['r0'], result['instructions']

    def put(self, data):
        address = (self.h.alloc(len(data) + 64) + 63) & ~63
        self.h.write(address, bytes(data))
        return address

    def compare(self, rng, picture, window, photo, pitch, extremes):
        """Both pictures of one layout, whose rectangles are (left, top, width, height): the instructions of each."""
        layout = self.put(struct.pack('<13I', *picture, *window, *photo, 0))
        rows = picture[1] + picture[3]
        data = rng.integers(0, 256, pitch * rows, dtype=np.uint8)
        if extremes:
            data = np.where(data < 128, 0, 255).astype(np.uint8)
        pictures, counts = [], []
        for name, need in (('plain_picture', 'plain_bytes'), ('lanes_picture', 'FM_MatteLanes_bytes')):
            pixels = self.put(data.tobytes() + GUARD)
            bytes_needed = self.run_all(need, (layout,))[0]
            work = self.put(b'\xa5' * bytes_needed + GUARD)
            left, count = self.run_all(name, (layout, pixels, pitch, work, bytes_needed))
            self.assertEqual(left, 0)
            self.assertEqual(bytes(self.h.read(work + bytes_needed, 64)), GUARD)
            pictures.append(bytes(self.h.read(pixels, pitch * rows + 64)))
            counts.append(count)
        self.assertTrue(pictures[0] == pictures[1], (picture, window, photo, pitch))
        self.assertNotEqual(pictures[0][:-64], data.tobytes())
        return counts

    def test_random_layouts(self):
        self.random_layouts(5)

    def test_more_random_layouts(self):
        self.random_layouts(7)

    def random_layouts(self, seed):
        rng = np.random.default_rng(seed)
        for k in range(20):
            width, height, most = 2 * int(rng.integers(8, 200)), int(rng.integers(8, 120)), 8 if k % 4 == 0 else 2
            w = 2 * int(rng.integers(width // most // 2 + 1, width // 2 + 1))
            h = int(rng.integers(height // most + 1, height + 1))
            x, y = 2 * int(rng.integers(0, (width - w) // 2 + 1)), int(rng.integers(0, height - h + 1))
            left, top = 2 * int(rng.integers(0, x // 2 + 1)), int(rng.integers(0, y + 1))
            self.compare(rng, (0, 0, width, height), (left, top, width - left, height - top), (x, y, w, h),
                         2 * width + 4 * int(rng.integers(0, 9)), k % 2)
            self.tearDown(); self.setUp()               # the harness's memory is taken once

    def full_rows(self, width, height, window):
        """96 rows as wide as an L picture's: the lanes take about half the instructions."""
        left = (6240 - window) // 2 // 8 * 8
        plain, lanes = self.compare(np.random.default_rng(6), (0, 0, 6240, 96), (left, 0, window, 96),
                                    (left + (window - width) // 2, (96 - height) // 2, width, height), 12512, False)
        print(f'{width} x {height}: {plain:,} instructions alone, {lanes:,} by the lanes')
        self.assertLess(lanes, 0.52 * plain, (width, plain, lanes))

    def test_full_rows_take_half_the_instructions_at_1_percent(self):
        self.full_rows(6024, 92, 6144)

    def test_full_rows_take_half_the_instructions_at_5_percent(self):
        self.full_rows(5424, 84, 5968)

    def test_full_rows_take_half_the_instructions_at_25_percent(self):
        self.full_rows(3552, 54, 5328)


if __name__ == '__main__':
    unittest.main()
