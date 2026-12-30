"""HALATION's lanes with their ARM pixel loops (arch/arm32/lanes.S), built by the X-Processor 4 compiler and run on an
emulated Cortex-A7: the plain passes' bytes, and the host build's, on random pictures, every strength, color and size, in
fewer instructions."""
import ctypes as ct
import dataclasses
import shlex
import struct
import subprocess
import tempfile
import unittest
from pathlib import Path

import numpy as np

from decomp.mods.lib.halation.tests import halation_host
from decomp.mods.lib.tests.arm_routine import ArmRoutine, BASE
from decomp.tools import build_cpu, build_toolchain

LIB = Path(__file__).resolve().parents[1]
MODS = LIB.parents[1]
ROOT = MODS.parents[1]
CPU = build_cpu.PROFILES['xprocessor4']
WORDS = [name for name, _ in halation_host.Config._fields_]
GUARD = 0xA5


def build(directory, even):
    """The lanes unit, the plain loops and the fixture as the X-T4's mods are compiled, with FM_HALATION_EVEN or without:
    (code, name to address)."""
    from elftools.elf.elffile import ELFFile
    tools = build_toolchain.resolve(CPU.toolchain, ROOT, None)
    if not Path(tools.cc).is_file():
        raise unittest.SkipTest(f'{tools.root} unavailable')
    includes = [f'-I{LIB}', *(f'-I{MODS / "lib" / name / "include"}' for name in ('halation', 'color', 'libc', 'row-crew'))]
    flags = [*shlex.split(CPU.flags), '-O2', '-std=gnu99', '-ffreestanding', '-fno-builtin', '-fno-common', '-ffunction-sections',
             '-fno-strict-aliasing', '-fno-asynchronous-unwind-tables', '-Wall', '-Werror', '-DXP4_TARGET=1', '-DA7_CARD_TARGET=1',
             f'-DFM_HALATION_EVEN={even}']
    sources = ['halation_lanes.c', 'arch/arm32/lanes.S', 'arch/arm32/pairs.S', 'arch/arm32/extract_row.S',
               'tests/fixture/lanes_arm.c', '../still-passes/xpp/uldivmod.c', '../libc/string.c']
    objects = []
    for k, source in enumerate(sources):
        objects.append(str(directory / f'{k}.o'))
        subprocess.run([str(tools.cc), *flags, *includes, '-c', str(LIB / source), '-o', objects[-1]], check=True)
    elf = directory / 'lanes.elf'
    subprocess.run([str(tools.ld), f'-Ttext=0x{BASE:x}', '-e', '0', '--gc-sections', '-u', 'plain_picture', '-u', 'lanes_picture',
                    '-u', 'FM_HaloLanes_bytes', '-u', 'x70_halo_prepare', '-u', 'x70_halo_setting_config',
                    '-o', str(elf), *objects], check=True)
    subprocess.run([str(tools.objcopy), '-O', 'binary', str(elf), str(directory / 'lanes.bin')], check=True)
    with elf.open('rb') as stream:
        symbols = {s.name: s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols() if s.name}
    return (directory / 'lanes.bin').read_bytes(), symbols


def picture(rng, width, height, kind):
    y = np.clip(rng.normal(24, 5, (height, width)), 0, 255)
    chroma = np.clip(rng.normal(128, 20, (height, width // 2, 2)), 0, 255)
    if kind == 'lamps':
        yy, xx = np.mgrid[:height, :width]
        for _ in range(5):
            y[np.hypot(xx - rng.integers(width), yy - rng.integers(height)) <= rng.integers(2, 14)] = 255
        y[:, -1] = 255
    elif kind == 'noise':
        y = rng.integers(0, 256, (height, width)); chroma = rng.integers(0, 256, (height, width // 2, 2))
    out = np.empty((height, width // 2, 4), np.uint8)
    out[..., 0], out[..., 1], out[..., 2:] = y[:, ::2], y[:, 1::2], chroma
    return out


class LanesArm(ArmRoutine, unittest.TestCase):
    EVEN = 0

    @classmethod
    def setUpClass(cls):
        with tempfile.TemporaryDirectory() as directory:
            cls.code, cls.symbols = build(Path(directory), cls.EVEN)
        cls.host = halation_host.Engine(halation_host.build(half=0, even=cls.EVEN))

    def run_all(self, name, args, budget=60_000_000):
        result = self.h.call(self.symbols[name], args, max_instructions=budget, inject_interrupts=False)
        self.assertIsNone(result['failure'], result['failure'])
        self.assertTrue(result['returned'])
        value = result['registers']['r0']
        return value - (1 << 32) if value >> 31 else value, result['instructions']

    def put(self, data):
        address = self.h.alloc(len(data) + 64)
        address = (address + 63) & ~63
        self.h.write(address, bytes(data))
        return address

    def compare(self, seed, width, height, kind, setting, cell, scale, pitch=0, at_line=0, budget=60_000_000):
        """pitch: bytes a row, else a random pad; at_line: the first row's place in its cache line."""
        rng = np.random.default_rng(seed)
        tables = self.put(bytes(ct.sizeof(halation_host.Tables) + 64))
        config = self.put(bytes(256))
        self.assertEqual(self.run_all('x70_halo_setting_config', (*setting, 6000, config))[0], 0)
        self.assertEqual(self.run_all('x70_halo_prepare', (config, tables))[0], 0)
        at = tables + halation_host.Tables.config.offset
        self.h.write(at + 4 * WORDS.index('reduction'), struct.pack('<I', cell))
        self.h.write(at + 4 * WORDS.index('scale'), struct.pack('<I', scale))
        packed, pad = picture(rng, width, height, kind), 4 * int(rng.integers(0, 9))
        stride = pitch or width * 2 + pad
        rows = np.full((height, stride), GUARD, np.uint8)
        rows[:, :width * 2] = packed.reshape(height, -1)
        columns, cells = (width + cell - 1) // cell, ((width + cell - 1) // cell) * ((height + cell - 1) // cell)
        planes = [self.put(bytes(cells * 2)) for _ in range(4)]
        workspace = self.put(struct.pack('<7I', *planes, cells, self.put(bytes(columns * 4)), columns))
        images, results, before = [], [], 64 + at_line
        for name in ('plain_picture', 'lanes_picture', 'lanes_picture'):
            data = self.put(bytes([GUARD]) * before + rows.tobytes() + bytes([GUARD]) * 64) + before
            raster = self.put(struct.pack('<4I', data, width, height, stride))
            if name == 'plain_picture':
                args = (raster, tables, workspace, self.put(bytes(columns * 8)))
            else:
                check = len(images) - 1
                need = self.run_all('FM_HaloLanes_bytes', (raster, tables, check))[0]
                block = (self.h.alloc(need + 512) + 255) & ~255
                self.h.write(block, bytes([GUARD]) * (need + 64))
                args = (raster, tables, block, need, check)
            results.append(self.run_all(name, args, budget))
            images.append(bytes(self.h.read(data, len(rows) * stride)))
            self.assertEqual(bytes(self.h.read(data - before, before) + self.h.read(data + len(rows) * stride, 64)),
                             bytes([GUARD]) * (before + 64))
            if name != 'plain_picture':
                self.assertEqual(bytes(self.h.read(block + need, 64)), bytes([GUARD]) * 64)
        label = (seed, width, height, kind, setting, cell, scale)
        self.assertEqual([lit for lit, _ in results], [results[0][0]] * 3, label)
        self.assertTrue(images[0] == images[1] == images[2], label)
        chosen = dataclasses.replace(self.host.setting(*setting, 6000), reduction=cell, scale=scale)
        expected, _ = self.host.run(packed, chosen)             # and the C on this computer
        rows[:, :width * 2] = expected.reshape(height, -1)
        self.assertTrue(images[0] == rows.tobytes(), label)
        rows[:, :width * 2] = packed.reshape(height, -1)
        return results[0], results[1], images[0] != rows.tobytes()

    def test_every_setting_gives_the_plain_bytes(self):
        glowing = 0
        # Every strength with every color, every size with both: the host check has all of them together.
        for seed, setting in enumerate((s, c, (s + c) % 3) for s in (1, 2, 3, 4) for c in range(3)):
            glowing += self.compare(seed, 224 + 2 * (seed % 29), 97 + seed, 'lamps', setting, 28, 179)[2]
            self.tearDown(); self.setUp()                       # the harness's memory is taken once
        self.assertGreater(glowing, 8)

    def test_every_cell_size_and_cut_edges(self):
        for seed, cell in enumerate(range(4, 65, 4)):
            width = 2 * (cell + 1 + seed) if seed % 2 else cell * 4
            self.compare(100 + seed, width, cell * 2 + 1 + seed, ('noise', 'lamps', 'dark')[seed % 3], (3, seed % 3, 2),
                         cell, 64 + 28 * seed)
            self.tearDown(); self.setUp()

    def test_a_photo_inside_a_wider_picture(self):
        """6240 columns in rows of 0x3400 bytes that start in the middle of a cache line (a Clarity photo's plane): the
        bytes beside them stay."""
        self.assertTrue(self.compare(3, 6240, 60, 'lamps', (3, 2, 2), 28, 179, pitch=0x3400, at_line=0x20,
                                     budget=300_000_000)[2])

    def test_the_lanes_take_fewer_instructions(self):
        (lit, plain), (_, lanes), _ = self.compare(7, 1120, 560, 'lamps', (3, 0, 2), 28, 179)
        self.assertGreater(lit, 0)
        self.assertLess(lanes, 0.85 * plain, (plain, lanes))


class LanesArmEven(LanesArm):
    """The even light (FM_HALATION_EVEN), as the X-T4's cards have it."""
    EVEN = 1


if __name__ == '__main__':
    unittest.main()
