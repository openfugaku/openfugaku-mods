"""Execute the allocator: placement, font and mod exclusion, release and refusal."""
from pathlib import Path
import struct
import unittest

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
from decomp.mods.lib.tests import modtest
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source
from elftools.elf.elffile import ELFFile
from decomp.mods.lib.tests import shared_words

TILE = 628*4*336


class SpareMemoryTests(unittest.TestCase):
    def load(self):
        build = modtest.runtime(LIB/'tests/probe')
        manifest = modtest.load_manifest(build)
        with (build/'mods.elf').open('rb') as stream:
            self.symbols = {s.name: s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}
        self.h = FirmwareHarness(firmware=firmware_for_source(__file__), sections=('kernel0', 'section4', 'section5', 'overlay48'), ram_fixture=(),
            payloads=[(int(r['address'], 16), (build/r['file']).read_bytes()) for r in manifest['regions']],
            patches=shared_words.patches(manifest['words'], ('kernel0', 'section4', 'section5', 'overlay48')),
            fetch_guard=True)

    def call(self, name, *args):
        r = self.h.call(self.symbols[name], args, max_instructions=200000)
        self.assertTrue(r['returned'], r)
        self.assertIsNone(r['failure'], r)
        return r['return_value']

    def reserve(self, size, alignment=64):
        return self.call('x70_spare_memory_reserve', size, alignment)

    def first_free(self, alignment=64):
        """Low range start after this build's own mod region (runtime builds
        link at 0x390000), uncached."""
        end = max(0x390000, self.symbols['__x70mod_region_end'] & 0x3fffffff)
        return 0x40000000 | (end + alignment - 1) & ~(alignment - 1)

    @property
    def high(self):
        """The 0x1f40000..0x2000000 range (uncached) after the buffers the build planned there."""
        start, end = (self.symbols[f'__x70mod_memory_places_{edge}'] for edge in ('start', 'end'))
        places = [struct.unpack('<II', self.h.read(at, 8)) for at in range(start, end, 12)]
        ends = [stop for first, stop in places if 0x1f40000 <= first < 0x2000000]
        self.assertEqual(sum(stop - first for first, stop in places), sum(stop - first for first, stop in places
                                                                         if 0x1f40000 <= first < 0x2000000))
        self.assertTrue(ends)
        return 0x40000000 | (max(ends) + 63) & ~63

    PRE_TEXT = 0x42488000  # uncached start of the 0x2488000..0x2568000 range

    def test_uses_smallest_gap_and_reuses_released_storage(self):
        self.load()
        base = self.first_free()
        low_end = 0x40600000  # uncached end of the 0x390000..0x600000 range
        self.assertLessEqual(base, low_end)
        low_tiles, remainder = divmod(low_end - base, TILE)
        # The pre-text range is the smallest that holds a tile; then the low range.
        expected = [self.PRE_TEXT] + [base + index * TILE for index in range(low_tiles)]
        tiles = [self.reserve(TILE) for _ in expected]
        self.assertEqual(tiles, expected)
        self.assertEqual(self.reserve(TILE), 0)
        if remainder:
            self.assertEqual(self.reserve(remainder), base + low_tiles * TILE)
        # The remaining pre-text space cannot fit this cache; the high range can.
        self.assertEqual(self.reserve(96*4*144*3), self.high)
        self.assertEqual(self.reserve(0x120000), 0)
        tile = tiles[-1]
        self.call('x70_spare_memory_release', tile)
        self.assertEqual(self.reserve(TILE), tile)            # reused in place
        self.assertEqual(self.reserve(0x270001), 0)           # larger than any range
        self.assertEqual(self.reserve(0), 0)
        self.assertEqual(self.reserve(64, 3), 0)               # alignment not a power of two

    def test_small_caches_preserve_room_for_a_native_framebuffer(self):
        self.load()
        caches = [self.reserve(size, 8) for size in
                  (0x26000, 0x6000, 0x70000, 0x70000)]
        self.assertTrue(all(caches))
        framebuffer = self.reserve(720 * 480 * 4, 4096)
        self.assertNotEqual(framebuffer, 0)
        self.assertEqual(framebuffer % 4096, 0)
        ranges = [(address & 0x3fffffff, size) for address, size in
                  zip([*caches, framebuffer],
                      (0x26000, 0x6000, 0x70000, 0x70000, 720 * 480 * 4))]
        for index, (start, size) in enumerate(ranges):
            for other, count in ranges[index + 1:]:
                self.assertTrue(start + size <= other or other + count <= start)

    def test_alignment_and_slot_limit(self):
        self.load()
        base = self.high  # the smallest gap
        self.assertEqual(self.reserve(4), base)
        self.assertEqual(self.reserve(4, 0x1000), (base + 4 + 0xfff) & ~0xfff)
        for _ in range(14): self.assertNotEqual(self.reserve(4), 0)
        self.assertEqual(self.reserve(4), 0)                   # sixteen reservations

    def test_cached_allocations_own_whole_lines_and_reuse_as_uncached(self):
        self.load()
        first = self.call('x70_spare_memory_reserve_cached', 33, 8)
        self.assertNotEqual(first, 0)
        self.assertLess(first, 0x40000000)
        self.assertEqual(first % 32, 0)
        neighbor = self.reserve(4, 4) & 0x3fffffff
        self.assertTrue(neighbor + 4 <= first or first + 64 <= neighbor)
        self.h.write(first, b'cached allocation')
        self.call('x70_spare_memory_release', first)
        # The same reservation can now become a GPU/uncached buffer. ARM
        # execution covers the clean/invalidate + DSB path on release.
        reused = self.reserve(64, 32)
        self.assertEqual(reused, first | 0x40000000)
        self.assertEqual(self.h.read(reused, 17), b'cached allocation')
        self.call('x70_spare_memory_release', reused)
        self.assertEqual(self.call('x70_spare_memory_reserve_cached', 64, 32), first)
        for size, alignment in ((0, 32), (0xffffffe1, 32), (4, 3), (4, 0)):
            self.assertEqual(self.call('x70_spare_memory_reserve_cached', size, alignment), 0)

    def test_reservations_do_not_overwrite_the_largest_language_font_load(self):
        self.load()
        # flashloader_overlay_reads at 0xaeae58: BIG5 reads 11 0x20000-byte
        # NAND pages to 0x6e0000. The old second range overlapped that bank.
        start, end = 0x6e0000, 0x840000
        font = bytes(range(256)) * ((end - start) // 256)
        self.h.write(start, font)
        # Every tile the ranges hold; how many depends on this build's own mod region.
        tiles = []
        while address := self.reserve(TILE):
            tiles.append(address)
            physical = address & 0x3fffffff
            self.assertTrue(physical + TILE <= start or physical >= end)
            self.h.write(address, bytes([0xa5]) * TILE)
        self.assertGreaterEqual(len(tiles), 2)
        self.assertEqual(self.h.read(start, len(font)), font)

    def test_skips_this_builds_mod_region(self):
        self.load()
        start = self.reserve(0x130000)
        self.assertGreaterEqual(start & 0x3fffffff, 0x390000 + 0x100)
        self.assertEqual(start % 64, 0)
        end = self.symbols['__x70mod_region_end'] & 0x3fffffff
        self.assertGreaterEqual(start & 0x3fffffff, end)


if __name__ == '__main__':
    unittest.main()
