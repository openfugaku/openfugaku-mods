"""ARM32 ABI and target-address checks; the one geometry callee is observed.

The full capture trace executes original geometry/IRQ/JPEG separately. This
isolated harness does not claim to exercise sensor or DMA completion.
"""
from pathlib import Path
import struct
import unittest

ROOT = Path(__file__).resolve().parents[6]
from decomp.mods.lib.tests import modtest
from tools.emulator.prepare.harness import FirmwareHarness


class NativeCoreTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        fixture = Path(__file__).with_name('fixture')
        cls.build = modtest.runtime(fixture)
        cls.manifest = modtest.load_manifest(cls.build)
        cls.symbols = {s['name']: int(s['address'], 16) for s in cls.manifest['symbols']}

    def setUp(self):
        self.h = FirmwareHarness(firmware='x70-110', sections=('section4', 'section5'), ram_fixture=(),
            payloads=[(int(r['address'], 16), (self.build / r['file']).read_bytes())
                      for r in self.manifest['regions']])
        self.records = []
        self.geometry_result = 1

        def geometry(context):
            command = self.words(context.arg(1), 7)
            pointers = self.words(context.arg(2), 5)
            self.records.append(dict(stage=context.arg(0), command=command,
                count=context.arg(3), pointers=pointers,
                sources=[self.words(p, 7) for p in pointers[:2]],
                output=self.words(context.arg(4), 7), weights=self.words(command[3], 4)))
            return self.geometry_result

        self.h.stub(0x1182198, geometry, label='Declared geometry completion boundary; observe complete native mode-7 ABI')
        self.arguments = self.h.alloc(256, align=32)
        self.output = self.h.alloc(256, align=32)

    def tearDown(self):
        self.h.board.close()

    def words(self, address, count):
        return list(struct.unpack('<' + 'I' * count, self.h.read(address, count * 4)))

    def call(self, name, *arguments):
        result = self.h.call(self.symbols[name], arguments, max_instructions=100000, record_stores=True)
        self.assertTrue(result['returned'], result['failure'])
        value = result['registers']['r0']
        return value if value < 0x80000000 else value - 0x100000000

    def test_complete_native_average_and_copy_packets_use_uncached_images(self):
        planes = [[address, 320, 40, 32, 8, 0] for address in (0x4000000, 0x5000000, 0x6000000)]
        self.h.write(self.arguments, struct.pack('<18I', *(v for p in planes for v in p)))
        for copy, weights in ((0, [128, 128, 0, 0]), (1, [256, 0, 0, 0])):
            self.assertEqual(self.call('nd_fixture_geometry', 123, self.arguments, copy), 0)
            record = self.records[-1]
            self.assertEqual(record['stage'], 123)
            self.assertEqual(record['count'], 2)
            self.assertEqual(record['command'][:3], [7, 0, 0])
            self.assertEqual(record['command'][4:], [0, 0, 0])
            self.assertEqual(record['pointers'][2:], [0, 0, 0])
            self.assertEqual(record['weights'], weights)
            for image, plane in zip(record['sources'] + [record['output']], planes):
                self.assertEqual(image, [0, plane[0] | 0x40000000, 320, 40, 32, 8, 0])

    def test_native_false_completion_becomes_io_failure(self):
        self.h.write(self.arguments, struct.pack('<18I',
            *[value for address in (0x4000000, 0x5000000, 0x6000000)
              for value in (address, 320, 40, 32, 8, 0)]))
        self.geometry_result = 0
        self.assertEqual(self.call('nd_fixture_geometry', 123, self.arguments, 0), -5)
        self.assertEqual(len(self.records), 1)

    def test_unequal_group_blends_keep_normalized_native_coefficients(self):
        self.h.write(self.arguments, struct.pack('<18I',
            *[value for address in (0x4000000, 0x5000000, 0x6000000)
              for value in (address, 320, 40, 32, 8, 0)]))
        for weight in (0, 1, 85, 128, 171, 255, 256):
            self.assertEqual(self.call('nd_fixture_blend', 123, self.arguments, weight), 0)
            self.assertEqual(self.records[-1]['weights'], [256-weight, weight, 0, 0])
        count = len(self.records)
        for weight in (257, 0xffffffff):
            self.assertEqual(self.call('nd_fixture_blend', 123, self.arguments, weight), -22)
        self.assertEqual(len(self.records), count)
        self.geometry_result = 0
        self.assertEqual(self.call('nd_fixture_blend', 123, self.arguments, 85), -5)

    def test_weighted_tree_adapter_rejects_invalid_pairs_before_native_submission(self):
        self.h.write(self.arguments, struct.pack('<18I',
            *[value for address in (0x4000000, 0x5000000, 0x6000000)
              for value in (address, 320, 40, 32, 8, 0)]))
        for a, b, copy in ((171, 85, 0), (256, 0, 1), (0, 256, 0)):
            self.assertEqual(self.call('nd_fixture_weighted', 123, self.arguments, a, b, copy), 0)
            self.assertEqual(self.records[-1]['weights'], [a, b, 0, 0])
        count = len(self.records)
        for a, b, copy in ((1, 1, 0), (256, 256, 0), (0xffffffff, 257, 0),
                            (128, 128, 1), (128, 128, 2)):
            self.assertEqual(self.call('nd_fixture_weighted', 123, self.arguments, a, b, copy), -22)
        self.assertEqual(len(self.records), count)

    def test_cpu_aliases_are_normalized_before_overlap_checks(self):
        record = [0, 0x44000000, 320, 40, 32, 8, 0x2100000]
        self.h.write(self.arguments, struct.pack('<7I', *record))
        self.assertEqual(self.call('nd_fixture_plane', self.arguments, self.output), 0)
        self.assertEqual(self.words(self.output, 6), [0x4000000, 320, 40, 32, 8, 0])
        record[1] = 0x4000000
        self.h.write(self.arguments, struct.pack('<7I', *record))
        self.assertEqual(self.call('nd_fixture_plane', self.arguments, self.output + 24), 0)
        self.assertEqual(self.words(self.output, 6), self.words(self.output + 24, 6))
        self.h.write(self.output + 48, struct.pack('<6I', 0x4000000, 320, 40, 32, 8, 0))
        self.assertEqual(self.call('nd_fixture_geometry', 123, self.output, 0), -98)
        self.assertFalse(self.records)

    def test_invalid_native_span_and_alignment_issue_no_geometry_request(self):
        for address, capacity, pitch in ((0x44000001, 320, 40), (0x5fffffe0, 320, 40),
                                         (0x64000000, 320, 40), (0x44000000, 310, 40),
                                         (0x44000000, 320, 39)):
            with self.subTest(address=address, capacity=capacity, pitch=pitch):
                self.h.write(self.arguments, struct.pack('<7I', 0, address, capacity, pitch, 32, 8, 0))
                self.assertEqual(self.call('nd_fixture_plane', self.arguments, self.output), -22)
        self.assertFalse(self.records)

    def test_outside_target_still_geometry_issues_no_request(self):
        for pitch, width, rows in ((9794, 9794, 8), (32, 32, 3265), (65536, 32, 8)):
            with self.subTest(pitch=pitch, width=width, rows=rows):
                self.h.write(self.arguments, struct.pack('<7I', 0, 0x44000000,
                    pitch * rows, pitch, width, rows, 0))
                self.assertEqual(self.call('nd_fixture_plane', self.arguments, self.output), -22)
        self.assertFalse(self.records)

if __name__ == '__main__':
    unittest.main()
