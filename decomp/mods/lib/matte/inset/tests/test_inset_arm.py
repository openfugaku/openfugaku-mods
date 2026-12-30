"""lib/matte/inset built by the camera toolchain and run on the emulated Cortex-A7: inset.c and bilinear.c with
arch/arm32/kernel.S give the host C's bytes. Prints the instructions of one row at 6240 pixels."""
import ctypes as ct
import struct
from pathlib import Path
import tempfile
import unittest

from elftools.elf.elffile import ELFFile
import numpy as np

from decomp.mods.lib.tests import arm_routine as ar
from decomp.mods.lib.matte.inset.tests import inset_host as host
from decomp.tools import build_toolchain, mod_ninja_compile, mod_ninja_link
from decomp.tools.ninja_toolchain import ensure_compiler

ROOT = host.ROOT
TOOLCHAIN = 'arm-gnu-13.2-armv7a'
NORMAL_SECTION = 0x1c0e     # 1 MiB, write-back, read/write
# (picture, window, photo), each (left, top, width, height): pair counts that leave every tail of the unrolled loops,
# wide and tall, the window the whole picture or a part of it.
LAYOUTS = tuple(host.Layout(*(host.Rect(*rect) for rect in rects)) for rects in (
    ((0, 0, 640, 126), (0, 0, 640, 126), (112, 22, 416, 81)), ((0, 0, 130, 97), (0, 0, 130, 97), (8, 6, 114, 85)),
    ((0, 0, 96, 144), (0, 0, 96, 144), (10, 15, 76, 114)), ((4, 2, 206, 137), (10, 9, 180, 120), (24, 23, 152, 92)),
    ((0, 0, 6240, 64), (0, 0, 6240, 64), (186, 2, 5866, 60))))
LARGE = host.Rect(0, 0, 6240, 4160)
LARGE_PHOTOS = dict(THIN=host.Rect(278, 186, 5682, 3788), MEDIUM=host.Rect(560, 374, 5118, 3412),
                    THICK=host.Rect(936, 624, 4368, 2912))


class ArmTests(unittest.TestCase):
    tearDown, call = ar.ArmRoutine.tearDown, ar.ArmRoutine.call

    def setUp(self):
        ar.ArmRoutine.setUp(self)
        # The kernel loads unaligned words from the camera's heap: normal memory, translation on, alignment check off.
        table, sections = 0x4000, np.arange(ar.RAM_SIZE >> 20, dtype='<u4') << 20 | NORMAL_SECTION
        self.board.write_physical(table, sections.astype('<u4').tobytes().ljust(0x4000, b'\0'))
        cpu = self.board.cpus[0]
        for crn, crm, op2, value in ((2, 0, 0, table), (2, 0, 2, 0), (3, 0, 0, 1)):     # TTBR0, TTBCR, DACR
            cpu.cpr_write(15, 0, crn, crm, op2, 0, False, value)
        control = cpu.cpr_read(15, 0, 1, 0, 0, 0, False)
        cpu.cpr_write(15, 0, 1, 0, 0, 0, False, control & ~2 | 1)

    @classmethod
    def setUpClass(cls):
        try:
            toolchain = build_toolchain.resolve(TOOLCHAIN, ROOT, None)
        except FileNotFoundError as error:
            raise unittest.SkipTest(str(error))
        if not toolchain.cc.is_file():
            raise unittest.SkipTest('install the pinned ARMv7-A toolchain')
        ensure_compiler(TOOLCHAIN, ROOT)
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            script = root / 'inset.ld'
            script.write_text(f'SECTIONS {{ . = {ar.BASE:#x}; .text : {{ *(.text*) *(.rodata*) }} }}\n')
            # The mod builds the C in Thumb state; ARM state here, for the harness calls entry points directly.
            objects = tuple(mod_ninja_compile.build_object(mod_ninja_compile.ObjectEdge(
                toolchain.cc, host.INSET / name, ('-O2', '-marm', '-mcpu=cortex-a7', '-mfloat-abi=soft', '-ffreestanding',
                                               *host.FLAGS[-4:])),
                root=root) for name in ('inset.c', 'bilinear.c', 'arch/arm32/kernel.S', '../../still-passes/xpp/uldivmod.c'))
            linked = mod_ninja_link.build(mod_ninja_link.LinkEdge(toolchain.ld, script, objects, flags=()), root=root).elf
            with linked.open('rb') as stream:
                elf = ELFFile(stream)
                cls.code = elf.get_section_by_name('.text').data()
                cls.symbols = {symbol.name: symbol['st_value'] for symbol in elf.get_section_by_name('.symtab').iter_symbols()}
        cls.dll = host.build()

    def plan(self, inset):
        """The camera's struct FM_MatteInset: the host's, with 4-byte pointers."""
        rects = b''.join(bytes(rect) for rect in (inset.picture, inset.window, inset.photo))
        return rects + struct.pack('<3I', self.symbols['FM_Matte_bilinear'], inset.up, inset.down)

    def arm(self, plane, layout, luma, batch):
        """The plane with its picture in the matte, drawn in batches of `batch` rows."""
        height, pairs, _ = plane.shape
        inset = host.plan(self.dll, layout)
        stride = 4 * pairs + 16
        rows = np.full((height, stride), 0xa5, np.uint8)
        rows[:, :4 * pairs] = plane.reshape(height, -1)
        pixels, plan = self.h.alloc(rows.nbytes + 8), self.h.alloc(ct.sizeof(inset) + 8)
        bytes_ = self.dll.FM_Matte_insetScratch(ct.byref(inset))
        scratch = self.h.alloc(bytes_ + 8)
        self.assertEqual(scratch % 8, 0)
        self.h.write(pixels, rows.tobytes())
        self.h.write(plan, self.plan(inset))
        self.h.write(scratch + bytes_, b'\xa5' * 8)
        self.call('FM_Matte_insetBegin', (pixels, stride, plan, scratch), 1_000_000)
        for first in range(0, layout.window.height, batch):
            self.call('FM_Matte_insetRows', (pixels, stride, plan, luma, scratch, first, batch),
                      batch * (100 * pairs + 20_000))
        out = np.frombuffer(self.h.read(pixels, rows.nbytes), np.uint8).reshape(height, stride)
        self.assertTrue((out[:, 4 * pairs:] == 0xa5).all())
        self.assertEqual(self.h.read(scratch + bytes_, 8), b'\xa5' * 8)
        return out[:, :4 * pairs].reshape(plane.shape)

    def test_arm_bytes_are_the_host_c(self):
        rng = np.random.default_rng(145)
        for layout in LAYOUTS:
            width = layout.picture.left + layout.picture.width + 4
            height = layout.picture.top + layout.picture.height + 1
            plane = rng.integers(0, 256, (height, width // 2, 4), np.uint8)
            plane[height // 2:] = rng.choice(np.array([0, 255], np.uint8), plane[height // 2:].shape)
            for luma, batch in ((255, 8), (0, 7), (255, 64)):
                np.testing.assert_array_equal(
                    self.arm(plane, layout, luma, batch), host.matted(self.dll, plane, layout, luma),
                    f'{layout.picture.width} x {layout.picture.height}, matte {luma}, {batch} rows')

    def test_instructions_of_a_row(self):
        """The cost at 6240 x 4160: one row of the photograph (the first, from rows 0 and 1), one of the border."""
        pixels, plan = self.h.alloc(3 * 12480), self.h.alloc(ct.sizeof(host.Inset))
        scratch = self.h.alloc(100_000)
        for size, photo in LARGE_PHOTOS.items():
            inset = host.plan(self.dll, host.Layout(LARGE, LARGE, photo, LARGE.height))
            self.assertLess(self.dll.FM_Matte_insetScratch(ct.byref(inset)), 100_000)
            inset.up, inset.down, inset.photo.top = 0, 0, 2      # the first row lands below the two it reads
            self.h.write(plan, self.plan(inset))
            columns = self.call('FM_Matte_insetBegin', (pixels, 12480, plan, scratch), 1_000_000)
            row = self.call('FM_Matte_insetRows', (pixels, 12480, plan, 255, scratch, 0, 1), 1_000_000)
            border = self.call('FM_Matte_insetRows', (pixels, 12480, plan, 255, scratch, photo.height, 1), 1_000_000)
            whole = columns + row * photo.height + border * (LARGE.height - photo.height)
            print(f'{size}: {photo.width} x {photo.height}, a row {row:,} instructions, a border row {border:,}, '
                  f'the columns {columns:,}, a photograph {whole / 1e6:.0f} million')
            self.assertLess(row, 110_000)


if __name__ == '__main__':
    unittest.main()
