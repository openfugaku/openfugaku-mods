"""lib/light-leaks with the X30's kernels (FM_LIGHT_LEAKS_R4: lit_glow.S), built by the camera's compiler and run as
an isolated ARMv7 routine, against the host build of the C every other body runs: x70_leak_rows gives the host's
bytes on the host tests' scenes and on random rows (every level and color, both looks; one, two and three glows;
padded rows, row splits, one pair wide), and each kernel alone gives the C arithmetic's bytes at the bounds of its
tables and at every short length."""
from importlib import import_module
from pathlib import Path
import struct
import tempfile
import unittest

import numpy as np

HERE = Path(__file__).resolve().parent
LIB = HERE.parent
ROOT = HERE.parents[4]
from decomp.mods.lib.tests import modtest  # noqa: E402
H = import_module('decomp.mods.lib.light-leaks.tests.light_leaks_host')
T = import_module('decomp.mods.lib.light-leaks.tests.test_host')

CODE = 0x200000
RETURN, STACK, RAM_SIZE, SCRATCH = 0x8000, 0xf00000, 0x1000000, (0x300000, 0xe00000)
LOOP_INSTRUCTIONS = 99, 117           # lit_glow.S's two-pair loop, without and with the expired maps
# The compiled C calls __aeabi_uidiv (glow_pairs, field build); the isolated routine has no runtime library.
DIVIDE = '''unsigned int __aeabi_uidiv(unsigned int n, unsigned int d);
unsigned int __aeabi_uidiv(unsigned int n, unsigned int d)
{
    unsigned int q = 0, bit = 1;
    while (d <= n && !(d & 0x80000000u)) { d <<= 1; bit <<= 1; }
    for (; bit; d >>= 1, bit >>= 1)
        if (n >= d) { n -= d; q |= bit; }
    return q;
}
'''
M32 = 0xffffffff


def build(directory):
    """light_leaks.c and lit_glow.S as the X30's mod build compiles them, linked at CODE: (code, symbols)."""
    from elftools.elf.elffile import ELFFile
    m = modtest.mod
    b = m.build
    flags = ' '.join((m.matching_flags(), m.mod_default_flags(), '-O2 -fno-strict-aliasing -Wall -Werror',
                      '-DFM_LIGHT_LEAKS_R4=1', f'-I{LIB/"include"}', f'-I{LIB.parent/"color/include"}'))
    (directory/'divide.c').write_text(DIVIDE)
    out = directory/'leaks'
    b.in_toolchain([f'{b.CC} {flags} -c {LIB/"light_leaks.c"} -o {out}-c.o',
                    f'{b.CC} {flags} -c {LIB/"arch/arm32/lit_glow.S"} -o {out}-k.o',
                    f'{b.CC} {flags} -c {directory/"divide.c"} -o {out}-d.o',
                    f'{b.LD} -Ttext=0x{CODE:x} -e 0 -o {out}.elf {out}-c.o {out}-k.o {out}-d.o',
                    f'{b.OBJCOPY} -O binary {out}.elf {out}.bin'])
    with open(f'{out}.elf', 'rb') as stream:
        symbols = {s.name: (s['st_value'], s['st_size'])
                   for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols() if s.name}
    return Path(f'{out}.bin').read_bytes(), symbols


class Routine:
    """One emulated board running a build."""

    def __init__(self, code, symbols):
        from fujimod.emulator.board import make_board
        from fujimod.emulator.definition import Asset, Definition, Image
        from fujimod.emulator.driver_harness import DriverHarness
        from fujimod.emulator.harness_inputs import CallerLayout, CodeImage, HarnessInputs
        from fujimod.emulator.harness_memory import MemoryLayout
        from fujimod.emulator.routine_board import RoutineBoard

        class Symbols:
            def entries(self, name): return ()
            def ranges(self, entry): return None
            def containing(self, address): return None
        execution = dict(processors=[dict(model='cortex-a7', released=True, mprofile=None, rprofile=None,
                                          registers=[['Pstate', 0x13], ['Sp', STACK]])],
                         ram=[dict(base=0, size=RAM_SIZE)],
                         mappings=[dict(core=0, address=0, physical=0, size=RAM_SIZE, permissions=7)],
                         dma_mappings=[dict(address=0, physical=0, size=RAM_SIZE, permissions=3)], peripherals=[],
                         decoders=[], instructions_per_tick=[1, 1])
        devices = dict(kind='xpp', cpus=[dict(mpidr=0x80000000, configuration_base=0xffff0000, cycles_per_tick=64)],
                       gic=dict(distributor=0xffff1000, cpu_interface=0xffff2000, lines=256), nodes=[])
        definition = Definition(execution, devices, (Asset('leaks', len(code)),), images=(Image('leaks', CODE),))
        self.board = make_board(definition, {'leaks': code})
        self.board.__enter__()
        caller = RoutineBoard(self.board, cpu_identity=(None,), device_graph={},
                              input_manifest={'scene': {}, 'assets': {}})
        inputs = HarnessInputs(board=caller, memory=MemoryLayout((0, RAM_SIZE), (), ()),
                               images=(CodeImage('light-leaks', CODE, code),),
                               reserved_images=((CODE, CODE + len(code)),),
                               caller=CallerLayout(RETURN, STACK, SCRATCH), symbols=Symbols(),
                               observed_memory=((0, RAM_SIZE),))
        self.h = DriverHarness(inputs, ram_fixture=(), fetch_guard=True)
        self.symbols = symbols
        self.plan = self.h.alloc(1024)
        self.field = self.h.alloc(16384)
        self.args = self.h.alloc(64)
        self.raster = self.h.alloc(SCRATCH[1] - SCRATCH[0] - 0x10000, align=64)

    def close(self):
        self.board.__exit__(None, None, None)

    def call(self, name, args, budget=400_000_000):
        r = self.h.call(self.symbols[name][0], args, max_instructions=budget, inject_interrupts=False)
        assert r['returned'] and r['failure'] is None, (name, r['failure'])
        return r

    def rows(self, packed, plan, padding=0, splits=()):
        """x70_leak_rows over the row ranges between `splits`, last first (as two cores might): the rows."""
        h, pairs, _ = packed.shape
        stride = pairs*4 + padding
        image = np.full((h, stride), 0xa7, np.uint8)
        image[:, :pairs*4] = packed.reshape(h, pairs*4)
        self.h.write(self.raster, image.tobytes() + b'\xa7'*64)
        self.h.write(self.plan, bytes(plan))
        assert self.call('x70_leak_field_build', (self.plan, pairs*2, h, self.field))['return_value'] == 0
        edges = [0, *splits, h]
        for first, end in reversed(list(zip(edges, edges[1:]))):
            self.call('x70_leak_rows', (self.plan, self.field, self.raster + first*stride, stride, pairs*2, first,
                                        end - first))
        out = np.frombuffer(self.h.read(self.raster, h*stride + 64), np.uint8)
        assert (out[h*stride:] == 0xa7).all(), 'bytes after the raster written'
        out = out[:h*stride].reshape(h, stride)
        assert (out[:, pairs*4:] == 0xa7).all(), 'row padding written'
        return out[:, :pairs*4].reshape(h, pairs, 4).copy()


def random_rows(rng, height, pairs):
    """Uniform bytes with black, white and saturated chroma mixed in."""
    packed = rng.integers(0, 256, (height, pairs, 4), dtype=np.uint8)
    extremes = np.array([(0, 0, 128, 128), (255, 255, 128, 128), (0, 255, 0, 255), (255, 0, 255, 0),
                         (0, 0, 0, 0), (255, 255, 255, 255)], np.uint8)
    mask = rng.random((height, pairs)) < 0.2
    packed[mask] = extremes[rng.integers(0, len(extremes), int(mask.sum()))]
    return packed


def lit_reference(words, u, du, v2, nx, ny, ty, tb, tr, maps=None):
    """light_leaks.c's lit_pairs for one glow (count 1), in Python integers."""
    out = []
    for w in words:
        v0, v1, cb, cr = w & 255, (w >> 8) & 255, (w >> 16) & 255, w >> 24
        t = u >> 12
        d2 = t*t + v2
        u += du
        ly = lb = lr = 0
        if d2 < 1 << 24:
            i = d2 >> 15
            ly, lb, lr = int(ty[i]), int(tb[i]), int(tr[i])
        if maps is not None:
            v0, v1, cb, cr = maps[v0], maps[v1], maps[256 + cb], maps[512 + cr]
        if ly | lb | lr:
            s0, s1, sc = 255 - v0, 255 - v1, 255 - ((v0 + v1) >> 1)
            n = (nx ^ ny) & M32
            n ^= n >> 15
            n = n*0x2c1b3c6d & M32
            n ^= n >> 12
            n1, n2, n0 = n >> 16, (n*0x297a2d39 & M32) >> 16, n & 65535
            v0 += (ly*s0 + n0) >> 16
            v1 += (ly*s1 + n1) >> 16
            cb = min(max(cb + ((lb*sc + n2) >> 16), 0), 255)
            cr = min(max(cr + ((lr*sc + (n2 ^ 0x5555)) >> 16), 0), 255)
        out.append(v0 | v1 << 8 | cb << 16 | cr << 24)
        nx = (nx + 2*0x1f123bb5) & M32
    return out


class LightLeaksArm(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        modtest.require_toolchain()
        cls.directory = tempfile.TemporaryDirectory()
        cls.code, cls.symbols = build(Path(cls.directory.name))
        cls.host = H.Engine(H.build())
        cls.arm = Routine(cls.code, cls.symbols)

    @classmethod
    def tearDownClass(cls):
        cls.arm.close()
        cls.directory.cleanup()

    def check(self, packed, plan, padding=0, splits=()):
        expected, _ = self.host.apply_split(packed, plan, splits, padding=padding)
        got = self.arm.rows(packed, plan, padding, splits)
        if not np.array_equal(got, expected):
            rows, columns = np.nonzero((got != expected).any(axis=2))
            self.fail(f'{len(rows)} pairs differ, first at row {rows[0]} pair {columns[0]}: '
                      f'{got[rows[0], columns[0]].tolist()} != {expected[rows[0], columns[0]].tolist()}')

    def scenes(self, expired):
        """The host tests' scenes at every level and color, padded rows and a split into row ranges."""
        e = self.host
        for (width, height), padding, splits in (((640, 320), 4, (100, 101)), ((1922, 121), 0, ()),
                                                 ((66, 130), 8, ()), ((2, 2), 0, ()), ((4896, 8), 12, (3,))):
            packed = T.scene(width, height)
            for level in (H.SUBTLE, H.STRONG):
                for color in range(3):
                    for seed in T.seeds_with_leak(e, level, color, count=2, start=11 + 7*color + 3*expired):
                        with self.subTest(size=(width, height), level=level, color=color, seed=seed):
                            self.check(packed, e.plan(seed, level, color, expired), padding, splits)

    def test_scenes_give_the_host_bytes(self):
        self.scenes(0)

    def test_expired_scenes_give_the_host_bytes(self):
        self.scenes(1)

    def test_random_rows_and_overlapping_glows(self):
        """Random rows under STRONG plans of one, two and three glows (two and three overlap: the C loop)."""
        rng = np.random.default_rng(30)
        e = self.host
        by_count = {1: [], 2: [], 3: []}
        seed = 1
        while min(len(v) for v in by_count.values()) < 3:
            plan = e.plan(seed, H.STRONG, seed % 3, (seed >> 2) & 1)
            if plan.blobs and len(by_count[plan.blobs]) < 3:
                by_count[plan.blobs].append(plan)
            seed += 1
        for count, plans in by_count.items():
            for k, plan in enumerate(plans):
                width, height = (722, 97) if k else (1000, 60)
                packed = random_rows(rng, height, width//2)
                with self.subTest(glows=count, plan=k, expired=plan.expired):
                    self.check(packed, plan, padding=4*k)

    def test_the_glow_kernel_alone_at_its_extremes(self):
        """x70_leak_lit_glow on synthetic tables reaching the bounds (luma 51200, chroma +-32512, an index past the
        edge), every stretch length 1..9 and a long one, both looks, against lit_reference."""
        rng = np.random.default_rng(7)
        h = self.arm.h
        tables = self.arm.field
        ty = rng.integers(0, 51201, 512)
        tb, tr = rng.integers(-32512, 32513, 512), rng.integers(-32512, 32513, 512)
        ty[:40:3], tb[1:40:3], tr[2:40:3] = 51200, -32512, 32512
        ty[504:] = tb[504:] = tr[504:] = 0              # a glow table's light past 1 - d of 64/4096 is 0
        h.write(tables, ty.astype('<u2').tobytes() + tb.astype('<i2').tobytes() + tr.astype('<i2').tobytes())
        maps = np.concatenate([rng.permutation(256) for _ in range(3)]).astype(np.uint8)
        h.write(self.arm.plan, maps.tobytes())
        loops = []
        for pairs in (*range(1, 10), 1001):
            for expired in (0, 1):
                words = [int(w) for w in random_rows(rng, 1, pairs).view('<u4').reshape(-1)]
                r = 4097 << 12
                du = int(rng.integers(2400, max(2401, 2*r//pairs)))
                u = int(rng.integers(-r, r - du*(pairs - 1)))
                v2 = int(rng.integers(0, 1 << 24))
                nx, ny = int(rng.integers(0, 1 << 32)), int(rng.integers(0, 1 << 32))
                h.write(self.arm.raster, struct.pack(f'<{pairs}I', *words) + b'\xa7'*8)
                h.write(self.arm.args, struct.pack('<9I', (u << 4) & M32, (du << 4) & M32, v2, nx, ny, tables,
                                                   tables + 1024, tables + 2048, self.arm.plan if expired else 0))
                got = self.arm.call('x70_leak_lit_glow', (self.arm.raster, self.arm.raster + 4*pairs, self.arm.args))
                out = list(struct.unpack(f'<{pairs}I', h.read(self.arm.raster, 4*pairs)))
                expected = lit_reference(words, u, du, v2, nx, ny, ty, tb, tr, maps.tolist() if expired else None)
                self.assertEqual(h.read(self.arm.raster + 4*pairs, 8), b'\xa7'*8)
                self.assertEqual(out, expected, (pairs, expired))
                if pairs == 1001:
                    loops.append(got['instructions'])
        # The loop runs (1001 - 1) / 2 times; the set-up, first pair and store of the last stay below 120.
        for instructions, loop in zip(loops, LOOP_INSTRUCTIONS):
            self.assertLess(instructions, loop*500 + 120)
            self.assertGreater(instructions, loop*500)

    def test_the_maps_kernel_alone(self):
        """x70_leak_expired_pairs at 0..9 and 1001 pairs: each byte through its map, nothing past the end."""
        rng = np.random.default_rng(8)
        h = self.arm.h
        maps = np.concatenate([rng.permutation(256) for _ in range(3)]).astype(np.uint8)
        h.write(self.arm.plan, maps.tobytes())
        for pairs in (*range(10), 1001):
            packed = random_rows(rng, 1, max(pairs, 1))[0, :pairs]
            h.write(self.arm.raster, packed.tobytes() + b'\xa7'*8)
            got = self.arm.call('x70_leak_expired_pairs', (self.arm.raster, self.arm.raster + 4*pairs, self.arm.plan))
            expected = np.stack([maps[packed[:, 0]], maps[packed[:, 1]], maps[256 + packed[:, 2].astype(int)],
                                 maps[512 + packed[:, 3].astype(int)]], axis=1).astype(np.uint8)
            self.assertEqual(h.read(self.arm.raster, 4*pairs + 8), expected.tobytes() + b'\xa7'*8, pairs)
            if pairs == 1001:
                self.assertLess(got['instructions'], 15*1001 + 30)


if __name__ == '__main__':
    unittest.main()
