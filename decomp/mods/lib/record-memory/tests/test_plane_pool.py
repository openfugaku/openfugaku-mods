"""Plane-pool ownership and grouping against explicit allocator boundaries.

The C fixture substitutes only reserve/release/ownership queries. It does not
model camera pixels, DMA, capture coexistence, or sensor timing.
"""
import ctypes as c
from pathlib import Path
import unittest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject


ROOT = Path(__file__).resolve().parents[5]
LIBRARY = Path(__file__).resolve().parents[1]
COMPILE_FLAGS = ("-fPIC", "-std=c99", "-Wall", "-Wextra", "-Werror")
INCLUDES = ((LIBRARY / "include").relative_to(ROOT),)
SOURCES = (LIBRARY / "planes.c", LIBRARY / "tests/plane_pool_fixture.c")
MAX_PLANES = 11
MAX_LEASES = 93
PLANE_BYTES = 31_961_088
JPEG_SLICE_BYTES = 2_466_592


class Memory(c.Structure):
    _fields_ = [('code', c.c_short), ('reserved', c.c_ushort), ('group', c.c_uint),
                ('entry', c.c_void_p), ('selected', c.c_uint), ('address', c.c_uint),
                ('bytes', c.c_uint)]


class Extent(c.Structure):
    _fields_ = [('start', c.c_uint), ('end', c.c_uint)]


class Limits(c.Structure):
    _fields_ = [('minimum', c.c_uint), ('maximum', c.c_uint),
                ('excluded_count', c.c_uint), ('excluded', c.POINTER(Extent))]


class Plane(c.Structure):
    _fields_ = [('address', c.c_uint), ('bytes', c.c_uint),
                ('first', c.c_uint), ('count', c.c_uint)]


class Pool(c.Structure):
    _fields_ = [('leases', Memory * MAX_LEASES), ('planes', Plane * MAX_PLANES),
                ('lease_count', c.c_uint), ('plane_count', c.c_uint)]


class PlanePoolTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        objects = tuple(
            HostObject(source.relative_to(ROOT), COMPILE_FLAGS, INCLUDES)
            for source in SOURCES
        )
        library = HostBuilder(ROOT).build_library(HostLink("plane-pool", objects))
        cls.lib = c.CDLL(str(library))
        cls.lib.x70_record_plane_pool_reserve.argtypes = (c.POINTER(Pool), c.c_uint, c.c_uint,
                                                           c.POINTER(Limits))
        cls.lib.x70_record_plane_pool_check.argtypes = (c.POINTER(Pool),)
        cls.lib.x70_record_plane_pool_reserve_budget.argtypes = (
            c.POINTER(Pool), c.c_uint, c.c_uint, c.POINTER(Limits), c.POINTER(c.c_uint))
        cls.lib.x70_record_plane_pool_release.argtypes = (c.POINTER(Pool),)
        cls.lib.plane_pool_fixture_reset.argtypes = (c.c_uint, c.c_uint)
        cls.lib.plane_pool_fixture_claim_external_jpeg.argtypes = (c.c_uint,)
        cls.lib.plane_pool_fixture_fail_release.argtypes = (c.c_uint,)
        cls.lib.plane_pool_fixture_set_check_status.argtypes = (c.c_int,)
        cls.lib.plane_pool_fixture_owned_count.restype = c.c_uint

    def setUp(self):
        self.lib.plane_pool_fixture_reset(0b11111, 88)
        self.pool = Pool()
        self.limits = Limits(0x08000000, 0x20000000, 0, None)

    def counter(self, name):
        return c.c_uint.in_dll(self.lib, name).value

    def array(self, name, count):
        return list((c.c_uint * count).in_dll(self.lib, name))

    def test_eleven_full_planes_use_expected_groups_batches_and_disjoint_extents(self):
        self.assertEqual(self.lib.x70_record_plane_pool_reserve(
            self.pool, 11, PLANE_BYTES, self.limits), 0)
        self.assertEqual(self.pool.plane_count, 11)
        self.assertEqual(self.pool.lease_count, 83)
        self.assertEqual(self.lib.plane_pool_fixture_owned_count(), 83)
        self.assertEqual(self.counter('fixture_check_calls'), 4)
        self.assertEqual(self.array('fixture_batch_group', 4), [21, 26, 27, 34])
        self.assertEqual(self.array('fixture_batch_count', 4), [2, 1, 2, 78])

        expected_groups = [21, 21, 26, 27, 27] + [34] * 6
        expected_first = [0, 1, 2, 3, 4, 5, 18, 31, 44, 57, 70]
        for index, (plane, expected_group) in enumerate(zip(self.pool.planes, expected_groups)):
            self.assertEqual(plane.bytes, PLANE_BYTES)
            self.assertEqual(plane.first, expected_first[index])
            self.assertEqual(self.pool.leases[plane.first].group, expected_group)
            if expected_group == 34:
                self.assertEqual(plane.count, 13)
                self.assertEqual(plane.address, self.pool.leases[plane.first].address & 0x3fffffff)
                self.assertEqual(sum(self.pool.leases[plane.first + offset].bytes for offset in range(13)),
                                 13 * JPEG_SLICE_BYTES)
                for offset in range(13):
                    lease = self.pool.leases[plane.first + offset]
                    self.assertEqual(lease.group, 34)
                    self.assertEqual(lease.address & 0x3fffffff,
                                     plane.address + offset * JPEG_SLICE_BYTES)
            else:
                self.assertEqual(plane.count, 1)
                self.assertGreaterEqual(self.pool.leases[plane.first].bytes, PLANE_BYTES)
        for index, first in enumerate(self.pool.planes):
            for second in self.pool.planes[index + 1:]:
                self.assertFalse(first.address < second.address + second.bytes and
                                 second.address < first.address + first.bytes)
        self.assertEqual(self.lib.x70_record_plane_pool_release(self.pool), 0)
        self.assertEqual(self.pool.lease_count, 0)

    def test_budget_preserves_native_working_slots_and_rejects_invalid_limits(self):
        for values in ((3, 0, 0), (0, 2, 0), (0, 0, 3)):
            budget = (c.c_uint * 3)(*values)
            self.assertEqual(self.lib.x70_record_plane_pool_reserve_budget(
                self.pool, 8, PLANE_BYTES, self.limits, budget), -22)
        self.assertEqual(self.counter('fixture_reserve_calls'), 0)
        budget = (c.c_uint * 3)(1, 0, 1)
        self.assertEqual(self.lib.x70_record_plane_pool_reserve_budget(
            self.pool, 8, PLANE_BYTES, self.limits, budget), 0)
        self.assertEqual(self.pool.lease_count, 80)
        self.assertEqual(self.array('fixture_batch_group', 3), [21, 27, 34])
        self.assertEqual(self.array('fixture_batch_count', 3), [1, 1, 78])
        self.assertEqual(self.lib.x70_record_plane_pool_release(self.pool), 0)

    def test_invalid_and_already_held_requests_do_not_allocate(self):
        for count, size in ((0, PLANE_BYTES), (12, PLANE_BYTES), (1, 0),
                            (1, 134_217_728 + 1)):
            with self.subTest(count=count, size=size):
                self.assertEqual(self.lib.x70_record_plane_pool_reserve(
                    self.pool, count, size, self.limits), -22)
                self.assertEqual(self.pool.lease_count, 0)
                self.assertEqual(self.pool.plane_count, 0)
        self.assertEqual(self.counter('fixture_reserve_calls'), 0)
        self.assertEqual(self.lib.x70_record_plane_pool_reserve(
            self.pool, 1, PLANE_BYTES, self.limits), 0)
        leases_before = bytes(self.pool.leases)
        calls_before = self.counter('fixture_reserve_calls')
        self.assertEqual(self.lib.x70_record_plane_pool_reserve(
            self.pool, 1, PLANE_BYTES, self.limits), -16)
        self.assertEqual(bytes(self.pool.leases), leases_before)
        self.assertEqual(self.counter('fixture_reserve_calls'), calls_before)
        self.assertEqual(self.lib.x70_record_plane_pool_release(self.pool), 0)

    def test_matte_canvas_assembles_more_than_one_source_plane(self):
        self.lib.plane_pool_fixture_reset(0, 88)
        self.assertEqual(self.lib.x70_record_plane_pool_reserve(
            self.pool, 1, 50_331_648, self.limits), 0)
        plane = self.pool.planes[0]
        self.assertEqual((plane.first, plane.count), (0, 21))
        self.assertEqual(plane.bytes, 50_331_648)
        self.assertEqual(sum(self.pool.leases[offset].bytes for offset in range(21)),
                         21 * JPEG_SLICE_BYTES)
        self.assertEqual(self.lib.x70_record_plane_pool_release(self.pool), 0)

    def test_large_composed_canvas_uses_the_same_contiguous_slices(self):
        # MATTE at 25% on a 4896x3264 still: 7344x5712 packed words.
        bytes_ = 7344 * 5712 * 2
        self.lib.plane_pool_fixture_reset(0, 88)
        self.assertEqual(self.lib.x70_record_plane_pool_reserve(
            self.pool, 1, bytes_, self.limits), 0)
        plane = self.pool.planes[0]
        self.assertEqual(plane.bytes, bytes_)
        self.assertEqual((plane.first, plane.count), (0, 35))
        self.assertEqual(plane.address, 0x12000000)
        self.assertEqual(self.lib.x70_record_plane_pool_release(self.pool), 0)

    def test_partial_allocation_failure_unwinds_reverse_and_preserves_external_owner(self):
        self.lib.plane_pool_fixture_reset(0, 11)
        self.lib.plane_pool_fixture_claim_external_jpeg(11)
        self.assertEqual(self.lib.x70_record_plane_pool_reserve(
            self.pool, 1, PLANE_BYTES, self.limits), 1)
        self.assertEqual(self.pool.lease_count, 0)
        self.assertEqual(self.pool.plane_count, 0)
        self.assertEqual(self.lib.plane_pool_fixture_owned_count(), 1)
        self.assertEqual(c.c_uint.in_dll(self.lib, 'fixture_external_owned').value, 1)
        released = self.array('fixture_release_log', 11)
        self.assertEqual(released, [0x12000000 + i * JPEG_SLICE_BYTES for i in range(10, -1, -1)])

    def test_plane_skips_a_gap_in_jpeg_slices_and_releases_the_skipped_ones(self):
        # X-E2S 2026-11-09: after one shot stock still held some slices, and
        # the first run of free slices was too short (status -98 every shot).
        self.lib.plane_pool_fixture_reset(0, 40)
        self.lib.plane_pool_fixture_claim_external_jpeg(5)
        self.lib.plane_pool_fixture_claim_external_jpeg(19)
        self.assertEqual(self.lib.x70_record_plane_pool_reserve(
            self.pool, 1, PLANE_BYTES, self.limits), 0)
        self.assertEqual(self.pool.plane_count, 1)
        self.assertEqual(self.pool.lease_count, 13)
        plane = self.pool.planes[0]
        self.assertEqual((plane.first, plane.count), (0, 13))
        self.assertEqual(plane.address, 0x12000000 + 6 * JPEG_SLICE_BYTES)
        for offset in range(13):
            self.assertEqual(self.pool.leases[offset].address & 0x3fffffff,
                             plane.address + offset * JPEG_SLICE_BYTES)
        self.assertEqual(self.lib.plane_pool_fixture_owned_count(), 13 + 2)
        self.assertEqual(self.lib.x70_record_plane_pool_release(self.pool), 0)
        self.assertEqual(self.lib.plane_pool_fixture_owned_count(), 2)

    def test_gaps_everywhere_refuse_and_release_everything(self):
        self.lib.plane_pool_fixture_reset(0, 40)
        for slot in range(4, 40, 5):
            self.lib.plane_pool_fixture_claim_external_jpeg(slot)
        self.assertEqual(self.lib.x70_record_plane_pool_reserve(
            self.pool, 1, PLANE_BYTES, self.limits), 1)
        self.assertEqual(self.pool.lease_count, 0)
        self.assertEqual(self.lib.plane_pool_fixture_owned_count(), 8)

    def test_eighty_eight_jpeg_slices_refuse_eleven_planes_without_overrun(self):
        self.lib.plane_pool_fixture_reset(0, 88)
        self.assertEqual(self.lib.x70_record_plane_pool_reserve(
            self.pool, 11, PLANE_BYTES, self.limits), 1)
        self.assertEqual(self.pool.lease_count, 0)
        self.assertEqual(self.pool.plane_count, 0)
        self.assertLessEqual(self.counter('fixture_peak_owned'), MAX_LEASES)
        self.assertEqual(self.counter('fixture_peak_owned'), 88)
        self.assertEqual(self.lib.plane_pool_fixture_owned_count(), 0)
        self.assertEqual(self.counter('fixture_release_calls'), 88)

    def test_reverse_release_failure_retains_unreleased_handles_for_retry(self):
        self.assertEqual(self.lib.x70_record_plane_pool_reserve(
            self.pool, 11, PLANE_BYTES, self.limits), 0)
        failed_address = self.pool.leases[80].address & 0x3fffffff
        self.lib.plane_pool_fixture_fail_release(failed_address)
        self.assertEqual(self.lib.x70_record_plane_pool_release(self.pool), -77)
        self.assertEqual(self.pool.lease_count, 81)
        self.assertEqual(self.pool.plane_count, 0)
        self.assertEqual(self.pool.leases[80].address & 0x3fffffff, failed_address)
        self.assertEqual(self.lib.plane_pool_fixture_owned_count(), 81)
        self.assertEqual(self.lib.x70_record_plane_pool_release(self.pool), 0)
        self.assertEqual(self.pool.lease_count, 0)
        self.assertEqual(self.lib.plane_pool_fixture_owned_count(), 0)
        self.assertEqual(self.counter('fixture_release_calls'), 84)

    def test_selected_set_check_failure_keeps_leases_until_valid_cleanup(self):
        self.assertEqual(self.lib.x70_record_plane_pool_reserve(
            self.pool, 2, PLANE_BYTES, self.limits), 0)
        owned = self.pool.lease_count
        self.lib.plane_pool_fixture_set_check_status(-2)
        self.assertEqual(self.lib.x70_record_plane_pool_check(self.pool), -2)
        self.assertEqual(self.pool.lease_count, owned)
        self.assertEqual(self.lib.plane_pool_fixture_owned_count(), owned)
        self.lib.plane_pool_fixture_set_check_status(0)
        self.assertEqual(self.lib.x70_record_plane_pool_check(self.pool), 0)
        self.assertEqual(self.pool.lease_count, owned)
        self.assertEqual(self.lib.x70_record_plane_pool_release(self.pool), 0)
        self.assertEqual(self.lib.plane_pool_fixture_owned_count(), 0)


if __name__ == '__main__':
    unittest.main()
