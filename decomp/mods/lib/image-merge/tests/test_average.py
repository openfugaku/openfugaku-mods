"""Maintained C ownership/scheduling against independent batch image means.

Host transfer callbacks stand in only for the generic tree's explicit adapter.
Original ARM/ISP execution is covered by the native Software ND trace.
"""
import ctypes as c
from pathlib import Path
import unittest

import numpy as np
from tools.ctest.ninja import HostBuilder, HostLink, HostObject

ROOT = Path(__file__).resolve().parents[5]
LIBRARY = Path(__file__).resolve().parents[1]
COMPILE_FLAGS = ("-fPIC", "-std=c99", "-Wall", "-Wextra", "-Werror")
INCLUDES = ((LIBRARY / "include").relative_to(ROOT),)


class Plane(c.Structure):
    # address is uintptr_t: pointer-width on the host, as on the cameras.
    _fields_ = [('address', c.c_size_t)] + [(name, c.c_uint) for name in
                                           ('capacity', 'pitch', 'row_bytes', 'rows', 'format')]


Transfer = c.CFUNCTYPE(c.c_int, c.c_void_p, c.POINTER(Plane), c.POINTER(Plane), c.POINTER(Plane), c.c_int)
WeightedTransfer = c.CFUNCTYPE(c.c_int, c.c_void_p, c.POINTER(Plane), c.POINTER(Plane),
                              c.POINTER(Plane), c.c_uint, c.c_uint, c.c_int)


class Average(c.Structure):
    _fields_ = [('buffers', Plane * 6), ('partial', Plane * 5), ('latest', Plane),
                ('occupied', c.c_uint), ('frames', c.c_uint), ('target', c.c_uint), ('busy', c.c_uint),
                ('borrowed', c.c_uint),
                ('fault', c.c_int), ('transfer', Transfer), ('context', c.c_void_p),
                ('weighted_transfer', WeightedTransfer), ('extra_buffers', Plane * 4),
                ('extra_partial', Plane * 4), ('buffer_count', c.c_uint), ('level_count', c.c_uint)]


class AverageTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        source = (LIBRARY / "average.c").relative_to(ROOT)
        objects = (HostObject(source, COMPILE_FLAGS, INCLUDES, optional_warnings=False),)
        library = HostBuilder(ROOT, cc="cc").build_library(
            HostLink("image-merge-average", objects)
        )
        cls.lib = c.CDLL(str(library))
        cls.lib.x70_image_average_begin.argtypes = (c.POINTER(Average), c.POINTER(Plane), c.POINTER(Plane),
                                                   c.c_uint, Transfer, c.c_void_p)
        cls.lib.x70_image_average_begin_weighted.argtypes = (c.POINTER(Average), c.POINTER(Plane),
                                                   c.POINTER(Plane), c.c_uint, WeightedTransfer, c.c_void_p)
        cls.lib.x70_image_average_begin_weighted_capacity.argtypes = (c.POINTER(Average), c.POINTER(Plane),
            c.c_uint, c.POINTER(Plane), c.c_uint, WeightedTransfer, c.c_void_p)
        cls.lib.x70_image_average_append.argtypes = (c.POINTER(Average), c.POINTER(Plane))
        cls.lib.x70_image_average_copy.argtypes = (c.POINTER(Average), c.POINTER(Plane))
        cls.lib.x70_image_average_ready.argtypes = (c.POINTER(Average),)
        cls.lib.x70_image_average_latest.argtypes = (c.POINTER(Average),)
        cls.lib.x70_image_average_latest.restype = c.POINTER(Plane)
        cls.lib.x70_image_plane_valid.argtypes = (c.POINTER(Plane),)
        cls.lib.x70_image_average_borrow.argtypes = (c.POINTER(Average), c.c_uint, c.POINTER(c.c_uint))
        cls.lib.x70_image_average_release.argtypes = (c.POINTER(Average), c.c_uint)
        cls.lib.x70_image_average_append_prepared.argtypes = (c.POINTER(Average), c.c_uint)
        cls.lib.x70_image_average_finalize.argtypes = (c.POINTER(Average), c.POINTER(Plane))
        cls.lib.x70_image_average_buffer.argtypes = (c.POINTER(Average), c.c_uint)
        cls.lib.x70_image_average_buffer.restype = c.POINTER(Plane)

    def setUp(self):
        self.average = Average()
        self.planes = (Plane * 6)(*[Plane(0x10000 + i * 0x1000, 8 * 40, 40, 32, 8, 0) for i in range(6)])
        self.storage = {p.address: np.full((8, 40), 0xa5, dtype=np.uint8) for p in self.planes}
        self.calls, self.errors = [], []
        self.fail_call = 0
        self.reenter = False
        self.callback = Transfer(self.transfer)
        self.weighted_callback = WeightedTransfer(self.weighted_transfer)

    def transfer(self, context, a_pointer, b_pointer, output_pointer, copy):
        try:
            a, b, output = a_pointer.contents, b_pointer.contents, output_pointer.contents
            self.calls.append((a.address, b.address, output.address, copy))
            self.assertNotIn(output.address, (a.address, b.address))
            self.assertTrue(self.average.busy)
            if self.reenter:
                self.assertEqual(self.lib.x70_image_average_append(self.average, a_pointer), -16)
                self.assertFalse(self.lib.x70_image_average_latest(self.average))
                self.assertEqual(self.lib.x70_image_average_copy(self.average, output_pointer), -16)
            if len(self.calls) == self.fail_call:
                return -5
            first = self.storage[a.address][:, :a.row_bytes].astype(np.uint16)
            second = self.storage[b.address][:, :b.row_bytes].astype(np.uint16)
            self.storage[output.address][:, :output.row_bytes] = first if copy else (first + second + 1) // 2
            return 0
        except Exception as error:
            self.errors.append(error)
            return -5

    def weighted_transfer(self, context, a_pointer, b_pointer, output_pointer, a_weight, b_weight, copy):
        try:
            a, b, output = a_pointer.contents, b_pointer.contents, output_pointer.contents
            self.calls.append((a.address, b.address, output.address, copy, a_weight, b_weight))
            self.assertEqual(a_weight + b_weight, 256)
            self.assertNotIn(output.address, (a.address, b.address))
            self.assertTrue(self.average.busy)
            if len(self.calls) == self.fail_call:
                return -5
            first = self.storage[a.address][:, :a.row_bytes].astype(np.uint32)
            second = self.storage[b.address][:, :b.row_bytes].astype(np.uint32)
            if copy:
                result = first
            else:
                result = (first * a_weight + second * b_weight + 128) // 256
            self.storage[output.address][:, :output.row_bytes] = result.astype(np.uint8)
            return 0
        except Exception as error:
            self.errors.append(error)
            return -5

    def source(self, number, pixels):
        address = 0x100000 + number * 0x1000
        self.storage[address] = np.pad(np.asarray(pixels, dtype=np.uint8).reshape(8, 32),
                                      ((0, 0), (0, 8)), constant_values=0x7b)
        return Plane(address, 320, 40, 32, 8, 0)

    def begin(self, first, count):
        self.assertEqual(self.lib.x70_image_average_begin(self.average, self.planes, first, count,
                                                        self.callback, None), 0)

    def test_every_strength_matches_independent_batch_tree_and_rounding_bound(self):
        for count in (2, 4, 8, 16):
            with self.subTest(frames=count):
                self.setUp()
                images = np.random.default_rng(910 + count).integers(0, 256, (count, 8, 32), dtype=np.uint16)
                sources = [self.source(i, pixels) for i, pixels in enumerate(images)]
                self.begin(sources[0], count)
                for source in sources[1:]:
                    self.assertEqual(self.lib.x70_image_average_append(self.average, source), 0)
                self.assertTrue(self.lib.x70_image_average_ready(self.average))
                result = self.storage[self.average.latest.address][:, :32]
                batch = images.copy()
                while len(batch) > 1:
                    batch = (batch[::2] + batch[1::2] + 1) // 2
                np.testing.assert_array_equal(result, batch[0])
                error = result - images.mean(axis=0)
                self.assertGreaterEqual(float(error.min()), 0)
                self.assertLessEqual(float(error.max()), np.log2(count) / 2)
                self.assertEqual(sum(not row[3] for row in self.calls), count - 1)
                for plane in self.planes:
                    self.assertTrue(np.all(self.storage[plane.address][:, 32:] == 0xa5), 'Raster padding overwritten')
                for source, image in zip(sources, images):
                    np.testing.assert_array_equal(self.storage[source.address][:, :32], image)
                self.assertFalse(self.errors, self.errors)

    def test_every_original_frame_has_equal_weight(self):
        for impulse in range(16):
            with self.subTest(impulse=impulse):
                self.setUp()
                sources = [self.source(i, np.full((8, 32), 240 if i == impulse else 0)) for i in range(16)]
                self.begin(sources[0], 16)
                for source in sources[1:]:
                    self.assertEqual(self.lib.x70_image_average_append(self.average, source), 0)
                self.assertTrue(np.all(self.storage[self.average.latest.address][:, :32] == 15))

    def test_validation_refuses_overflow_bad_pitch_and_overlap_before_transfer(self):
        first = self.source(0, np.zeros((8, 32)))
        # An address near the top of pointer space leaves no room for capacity.
        top = (1 << (8 * c.sizeof(c.c_size_t))) - 16
        for plane in (Plane(top, 320, 40, 32, 8, 0), Plane(1, 320, 31, 32, 8, 0),
                      Plane(1, 0xffffffff, 0x80000000, 32, 8, 0), Plane(1, 300, 40, 32, 8, 0)):
            self.assertEqual(self.lib.x70_image_plane_valid(plane), 0)
        original = self.planes[1].address
        self.planes[1].address = self.planes[0].address + 32
        self.assertEqual(self.lib.x70_image_average_begin(self.average, self.planes, first, 4,
                                                        self.callback, None), -98)
        self.planes[1].address = original
        self.begin(first, 4)
        self.assertEqual(self.lib.x70_image_average_append(self.average, first), -98)
        self.assertEqual(self.lib.x70_image_average_append(self.average, self.planes[0]), -98)
        wrong_format = self.source(1, np.ones((8, 32)))
        wrong_format.format = 1
        self.assertEqual(self.lib.x70_image_average_append(self.average, wrong_format), -22)
        self.assertEqual(self.average.frames, 1)
        self.assertFalse(self.calls)

    def test_invalid_target_and_active_restart_leave_state_unchanged(self):
        first = self.source(0, np.zeros((8, 32)))
        for count in (0, 1, 3, 17, 32):
            self.assertEqual(self.lib.x70_image_average_begin(self.average, self.planes, first, count,
                                                            self.callback, None), -22)
        self.begin(first, 2)
        before = bytes(self.average)
        self.assertEqual(self.lib.x70_image_average_begin(self.average, self.planes, first, 4,
                                                        self.callback, None), -16)
        self.assertEqual(bytes(self.average), before)

    def test_failed_transfer_poison_retains_ownership_and_refuses_later_work(self):
        sources = [self.source(i, np.full((8, 32), i)) for i in range(4)]
        self.begin(sources[0], 4)
        self.fail_call = 1
        self.assertEqual(self.lib.x70_image_average_append(self.average, sources[1]), -5)
        self.assertEqual(self.average.frames, 1)
        self.assertEqual(self.average.occupied, 1)
        self.assertEqual(self.average.partial[0].address, sources[0].address)
        before = len(self.calls)
        self.assertEqual(self.lib.x70_image_average_append(self.average, sources[2]), -5)
        self.assertFalse(self.lib.x70_image_average_ready(self.average))
        self.assertFalse(self.lib.x70_image_average_latest(self.average))
        self.assertEqual(len(self.calls), before)

    def test_inflight_transfer_refuses_reentrant_mutation(self):
        self.reenter = True
        first, second = [self.source(i, np.full((8, 32), 3 + i)) for i in range(2)]
        self.begin(first, 2)
        self.assertEqual(self.lib.x70_image_average_append(self.average, second), 0)
        self.assertFalse(self.errors, self.errors)

    def test_final_copy_preserves_padding_and_full_tree_refuses_an_extra_frame(self):
        first, second, third = [self.source(i, np.full((8, 32), i * 13)) for i in range(3)]
        self.begin(first, 2)
        self.assertEqual(self.lib.x70_image_average_append(self.average, second), 0)
        self.assertEqual(self.lib.x70_image_average_append(self.average, third), -28)
        self.assertEqual(self.lib.x70_image_average_copy(self.average, first), 0)
        self.assertTrue(np.all(self.storage[first.address][:, :32] == 7))
        self.assertTrue(np.all(self.storage[first.address][:, 32:] == 0x7b))
        self.assertEqual(self.lib.x70_image_average_copy(self.average, self.planes[0]), -98)

    def test_registration_reuses_two_free_planes_through_sixteen_frames(self):
        images = np.random.default_rng(526).integers(0, 256, (16, 8, 32), dtype=np.uint16)
        first = self.source(0, images[0])
        self.begin(first, 16)
        for image in images[1:]:
            slots = (c.c_uint * 2)(99, 99)
            self.assertEqual(self.lib.x70_image_average_borrow(self.average, 2, slots), 0)
            self.assertNotEqual(slots[0], slots[1])
            self.assertFalse(self.lib.x70_image_average_latest(self.average))
            self.assertEqual(self.lib.x70_image_average_append(self.average, first), -16)
            self.assertEqual(self.lib.x70_image_average_copy(self.average, first), -16)
            # Registration owns both buffers here. Its packed source/pyramid
            # scratch may be destroyed; only its completed warp is adopted.
            self.storage[self.planes[slots[0]].address][:, :32] = 0xff
            self.storage[self.planes[slots[1]].address][:, :32] = image
            self.assertEqual(self.lib.x70_image_average_append_prepared(self.average, slots[1]), -22)
            self.assertEqual(self.lib.x70_image_average_release(self.average, 1 << slots[0]), 0)
            self.assertEqual(self.lib.x70_image_average_append_prepared(self.average, slots[1]), 0)
            self.assertEqual(self.average.borrowed, 0)
        self.assertTrue(self.lib.x70_image_average_ready(self.average))
        batch = images
        while len(batch) > 1:
            batch = (batch[::2] + batch[1::2] + 1) // 2
        np.testing.assert_array_equal(self.storage[self.average.latest.address][:, :32], batch[0])
        self.assertEqual(len(self.calls), 15, 'Prepared frames need no extra full-frame copy')
        self.assertFalse(self.errors, self.errors)

    def test_borrow_failure_is_atomic_and_failed_adoption_retains_lease(self):
        first, second = [self.source(i, np.full((8, 32), i)) for i in range(2)]
        self.begin(first, 16)
        for _ in range(14):
            self.assertEqual(self.lib.x70_image_average_append(self.average, second), 0)
        slots = (c.c_uint * 3)(99, 99, 99)
        before = bytes(self.average)
        self.assertEqual(self.lib.x70_image_average_borrow(self.average, 3, slots), -28)
        self.assertEqual(list(slots), [99, 99, 99])
        self.assertEqual(bytes(self.average), before)
        self.assertEqual(self.lib.x70_image_average_borrow(self.average, 2, slots), 0)
        self.assertEqual(self.lib.x70_image_average_release(self.average, 1 << slots[0]), 0)
        self.assertEqual(self.lib.x70_image_average_release(self.average, 1 << slots[0]), -22)
        self.fail_call = len(self.calls) + 1
        self.assertEqual(self.lib.x70_image_average_append_prepared(self.average, slots[1]), -5)
        self.assertEqual(self.average.frames, 15)
        self.assertEqual(self.average.borrowed, 1 << slots[1])
        self.assertEqual(self.lib.x70_image_average_release(self.average, 1 << slots[1]), 0)
        self.assertFalse(self.lib.x70_image_average_latest(self.average))

    def test_weighted_finalize_uses_every_uneven_prefix_frame_and_preserves_tree(self):
        images = [0, 0, 0, 100, 100, 200, 200]
        sources = [self.source(i, np.full((8, 32), value)) for i, value in enumerate(images)]
        output = Plane(0x200000, 320, 40, 32, 8, 0)
        self.storage[output.address] = np.full((8, 40), 0xcc, dtype=np.uint8)
        self.assertEqual(self.lib.x70_image_average_begin_weighted(self.average, self.planes,
            sources[0], 8, self.weighted_callback, None), 0)
        for source in sources[1:]:
            self.assertEqual(self.lib.x70_image_average_append(self.average, source), 0)
        self.assertEqual(self.average.frames, 7)
        self.assertEqual(self.average.occupied, 0b00111)
        slots = (c.c_uint * 1)(99)
        self.assertEqual(self.lib.x70_image_average_borrow(self.average, 1, slots), 0)
        self.assertEqual(self.lib.x70_image_average_finalize(self.average, output), -16)
        self.assertEqual(self.average.borrowed, 1 << slots[0])
        self.assertEqual(self.lib.x70_image_average_release(self.average, 1 << slots[0]), 0)
        snapshot = bytes(self.average)
        self.assertEqual(self.lib.x70_image_average_finalize(self.average, output), 0)
        # Q8 rounding at the two folds gives the rounded mean of the three
        # power-of-two subtrees, with each original frame represented once.
        expected = (600 + 3) // 7
        self.assertEqual(int(self.storage[output.address][0, 0]), expected)
        self.assertEqual(bytes(self.average), snapshot)
        self.assertEqual([call[4:] for call in self.calls if not call[3]][-2:], [(171, 85), (146, 110)])
        self.assertTrue(np.all(self.storage[output.address][:, 32:] == 0xcc))
        self.assertFalse(self.errors, self.errors)

    def test_legacy_transfer_can_finalize_power_of_two_but_rejects_uneven_prefix(self):
        sources = [self.source(i, np.full((8, 32), i * 10)) for i in range(4)]
        output = Plane(0x200000, 320, 40, 32, 8, 0)
        self.storage[output.address] = np.full((8, 40), 0xcc, dtype=np.uint8)
        self.begin(sources[0], 4)
        for source in sources[1:3]:
            self.assertEqual(self.lib.x70_image_average_append(self.average, source), 0)
        self.assertEqual(self.lib.x70_image_average_finalize(self.average, output), -22)
        self.assertEqual(self.average.fault, 0)
        self.setUp()
        sources = [self.source(i, np.full((8, 32), i * 10)) for i in range(2)]
        self.storage[output.address] = np.full((8, 40), 0xcc, dtype=np.uint8)
        self.begin(sources[0], 2)
        self.assertEqual(self.lib.x70_image_average_append(self.average, sources[1]), 0)
        self.assertEqual(self.lib.x70_image_average_finalize(self.average, output), 0)
        self.assertTrue(np.all(self.storage[output.address][:, :32] == 5))

    def test_uneven_target_never_exposes_the_last_carry_as_a_complete_average(self):
        sources = [self.source(i, np.full((8, 32), i * 60)) for i in range(3)]
        output = Plane(0x200000, 320, 40, 32, 8, 0)
        self.storage[output.address] = np.full((8, 40), 0xcc, dtype=np.uint8)
        self.assertEqual(self.lib.x70_image_average_begin_weighted(self.average, self.planes,
            sources[0], 3, self.weighted_callback, None), 0)
        for source in sources[1:]:
            self.assertEqual(self.lib.x70_image_average_append(self.average, source), 0)
        self.assertEqual((self.average.frames, self.average.target), (3, 3))
        self.assertFalse(self.lib.x70_image_average_ready(self.average))
        self.assertEqual(self.lib.x70_image_average_finalize(self.average, output), 0)
        self.assertEqual(int(self.storage[output.address][0, 0]), 60)

    def test_opt_in_capacity_processes_32_through_256_frames_with_minimum_planes(self):
        for target in (32, 64, 128, 256):
            with self.subTest(target=target):
                self.setUp()
                level_count = target.bit_length()
                buffers = (Plane * level_count)(*[
                    Plane(0x10000 + i * 0x1000, 320, 40, 32, 8, 0)
                    for i in range(level_count)
                ])
                for plane in buffers:
                    self.storage[plane.address] = np.full((8, 40), 0xa5, dtype=np.uint8)
                images = np.random.default_rng(target).integers(0, 256, (target, 8, 32), dtype=np.uint16)
                sources = [self.source(i, image) for i, image in enumerate(images)]
                output = Plane(0x200000, 320, 40, 32, 8, 0)
                self.storage[output.address] = np.full((8, 40), 0xcc, dtype=np.uint8)
                self.assertEqual(self.lib.x70_image_average_begin_weighted_capacity(
                    self.average, buffers, level_count, sources[0], target,
                    self.weighted_callback, None), 0)
                self.assertEqual(self.average.buffer_count, level_count)
                self.assertEqual(self.average.level_count, level_count)
                self.assertIsNotNone(self.lib.x70_image_average_buffer(self.average, level_count - 1))
                self.assertFalse(self.lib.x70_image_average_buffer(self.average, level_count))
                for source in sources[1:]:
                    self.assertEqual(self.lib.x70_image_average_append(self.average, source), 0)
                self.assertTrue(self.lib.x70_image_average_ready(self.average))
                self.assertEqual(self.lib.x70_image_average_finalize(self.average, output), 0)
                batch = images
                while len(batch) > 1:
                    batch = (batch[::2] + batch[1::2] + 1) // 2
                np.testing.assert_array_equal(self.storage[output.address][:, :32], batch[0])
                np.testing.assert_array_equal(self.storage[sources[0].address][:, :32], images[0])
                self.assertFalse(self.errors, self.errors)

    def test_failed_prefix_finalization_retains_partials_and_poisons_output(self):
        sources = [self.source(i, np.full((8, 32), i * 20)) for i in range(7)]
        output = Plane(0x200000, 320, 40, 32, 8, 0)
        self.storage[output.address] = np.full((8, 40), 0xcc, dtype=np.uint8)
        self.assertEqual(self.lib.x70_image_average_begin_weighted(self.average, self.planes,
            sources[0], 8, self.weighted_callback, None), 0)
        for source in sources[1:]:
            self.assertEqual(self.lib.x70_image_average_append(self.average, source), 0)
        partials = {plane.address: self.storage[plane.address].copy()
                    for level, plane in enumerate(self.average.partial)
                    if self.average.occupied & (1 << level)}
        self.fail_call = len(self.calls) + 2  # Fail after output has an intermediate fold.
        self.assertEqual(self.lib.x70_image_average_finalize(self.average, output), -5)
        self.assertEqual((self.average.frames, self.average.occupied, self.average.fault), (7, 7, -5))
        for address, pixels in partials.items():
            np.testing.assert_array_equal(self.storage[address], pixels)
        calls = len(self.calls)
        self.assertEqual(self.lib.x70_image_average_finalize(self.average, output), -5)
        self.assertEqual(self.lib.x70_image_average_append(self.average, sources[0]), -5)
        self.assertFalse(self.lib.x70_image_average_latest(self.average))
        self.assertEqual(len(self.calls), calls)

    def test_capacity_admission_is_atomic_and_nine_planes_finalize_prefix_255(self):
        first = self.source(0, np.zeros((8, 32)))
        too_few = (Plane * 8)(*[
            Plane(0x10000 + i * 0x1000, 320, 40, 32, 8, 0) for i in range(8)
        ])
        before = bytes(self.average)
        self.assertEqual(self.lib.x70_image_average_begin_weighted_capacity(
            self.average, too_few, len(too_few), first, 256,
            self.weighted_callback, None), -28)
        self.assertEqual(bytes(self.average), before)
        self.assertTrue(np.all(self.storage[first.address][:, :32] == 0))

        self.setUp()
        buffers = (Plane * 9)(*[
            Plane(0x10000 + i * 0x1000, 320, 40, 32, 8, 0) for i in range(9)
        ])
        for plane in buffers:
            self.storage[plane.address] = np.full((8, 40), 0xa5, dtype=np.uint8)
        sources = [self.source(i, np.full((8, 32), i % 4)) for i in range(255)]
        output = Plane(0x200000, 320, 40, 32, 8, 0)
        self.storage[output.address] = np.full((8, 40), 0xcc, dtype=np.uint8)
        self.assertEqual(self.lib.x70_image_average_begin_weighted_capacity(
            self.average, buffers, 9, sources[0], 256, self.weighted_callback, None), 0)
        for source in sources[1:]:
            self.assertEqual(self.lib.x70_image_average_append(self.average, source), 0)
        self.assertEqual(self.average.frames, 255)
        self.assertEqual(self.average.occupied, 0xff)
        self.assertEqual(self.lib.x70_image_average_finalize(self.average, output), 0)
        expected = np.mean(np.arange(255) % 4)
        self.assertLessEqual(abs(int(self.storage[output.address][0, 0]) - expected), 2)
        self.assertFalse(self.errors, self.errors)

    def test_ten_plane_capacity_keeps_two_registration_leases_near_full(self):
        buffers = (Plane * 10)(*[
            Plane(0x10000 + i * 0x1000, 320, 40, 32, 8, 0) for i in range(10)
        ])
        for plane in buffers:
            self.storage[plane.address] = np.full((8, 40), 0xa5, dtype=np.uint8)
        first = self.source(0, np.full((8, 32), 9))
        self.assertEqual(self.lib.x70_image_average_begin_weighted_capacity(
            self.average, buffers, 10, first, 256, self.weighted_callback, None), 0)
        for i in range(1, 255):
            self.assertEqual(self.lib.x70_image_average_append(
                self.average, self.source(i, np.full((8, 32), 9))), 0)
        slots = (c.c_uint * 2)(99, 99)
        self.assertEqual(self.lib.x70_image_average_borrow(self.average, 2, slots), 0)
        self.assertEqual(sorted(slots), [8, 9])
        self.assertEqual(self.lib.x70_image_average_buffer(self.average, slots[0]).contents.address,
                         buffers[slots[0]].address)
        self.assertEqual(self.lib.x70_image_average_append(
            self.average, self.source(255, np.full((8, 32), 9))), -16)
        self.assertEqual(self.average.borrowed, (1 << slots[0]) | (1 << slots[1]))
        self.assertEqual(self.lib.x70_image_average_release(self.average, self.average.borrowed), 0)
        self.assertEqual(self.lib.x70_image_average_append(
            self.average, self.source(255, np.full((8, 32), 9))), 0)

    def test_eight_tree_buffers_keep_two_registration_leases_for_capacity_127(self):
        buffers = (Plane * 8)(*[
            Plane(0x10000 + i * 0x1000, 320, 40, 32, 8, 0) for i in range(8)
        ])
        for plane in buffers:
            self.storage[plane.address] = np.full((8, 40), 0xa5, dtype=np.uint8)
        first = self.source(0, np.full((8, 32), 9))
        self.assertEqual(self.lib.x70_image_average_begin_weighted_capacity(
            self.average, buffers, 8, first, 127, self.weighted_callback, None), 0)
        for i in range(1, 126):
            self.assertEqual(self.lib.x70_image_average_append(
                self.average, self.source(i, np.full((8, 32), 9))), 0)
        self.assertEqual(self.average.frames, 126)
        slots = (c.c_uint * 2)(99, 99)
        self.assertEqual(self.lib.x70_image_average_borrow(self.average, 2, slots), 0)
        self.assertEqual(len(set(slots)), 2)
        self.assertEqual(self.lib.x70_image_average_release(self.average, 1 << slots[0]), 0)
        self.assertEqual(self.lib.x70_image_average_append_prepared(self.average, slots[1]), 0)
        self.assertEqual(self.average.frames, 127)
        self.assertEqual(self.lib.x70_image_average_borrow(self.average, 2, slots), -28)


if __name__ == '__main__':
    unittest.main()
