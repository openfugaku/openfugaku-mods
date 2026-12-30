"""A zoomed Resize packet retains the center of its larger source buffer."""
import struct
import unittest

from decomp.mods.aspect_ratio.tests import test_capture_geometry as geometry


class TeleconverterGeometryCases(geometry.CaptureGeometry):
    def test_zoomed_source_center_is_preserved(self):
        for f in self.fixtures():
            self.select(f, 'shape_desqueeze_item', 0)
            for aspect in geometry.RATIOS:
                self.select(f, 'shape_aspect_item', geometry.ORDER.index(aspect))
                for function in ('desqueeze_setup_descriptors', 'desqueeze_initialize_stream'):
                    # Unity and zoomed primary/decimated RAF-preview inputs.
                    for shift, width, height in ((0, 4896, 3264), (0, 3456, 2304),
                                                  (0, 2496, 1664), (1, 1920, 1280)):
                        for zoom in (100, 125, 178):
                            sx = ((4896 >> shift) - 1) * 4096 * 100 // ((width - 1) * zoom)
                            sy = ((3264 >> shift) - 1) * 4096 * 100 // ((height - 1) * zoom)
                            limits = (((4896 >> shift) - 1) << shift,
                                      ((3264 >> shift) - 1) << shift)
                            resize = [1, shift, sx, sy, 0x3000000, 4944, 4896, 3264,
                                      *limits, 0, width, 0, 0, width, height, width - 1, height - 1, 0, 0]
                            with self.subTest(build=f.build.name, aspect=aspect, function=function,
                                              shift=shift, zoom=zoom):
                                image, _ = self.encode(f, function, width, height, resize)
                                c = struct.unpack('<20I', f.h.read(image + 0x130, 80))
                                offset = (c[4] - resize[4]) // 2
                                top, left = divmod(offset, resize[5])
                                # Twice the mapped source center. Eight-pixel address
                                # alignment permits at most four pixels of horizontal drift.
                                self.assertLessEqual(abs(2 * left + c[8] - limits[0]), 8, c)
                                self.assertLessEqual(abs(2 * top + c[9] - limits[1]), 2, c)
                                self.assertGreaterEqual((c[8] >> shift) * 4096, (c[14] - 1) * c[2])
                                self.assertGreaterEqual((c[9] >> shift) * 4096, (c[15] - 1) * c[3])
                                self.assertEqual(c[4] % 16, 0)
                                parameters = f.h.alloc(0x100)
                                self.assertEqual(f.call(f.symbols['image_warp_build_parameters'],
                                                        (image + 0x130, parameters)), 0)


class TestReleaseTeleconverterGeometry(TeleconverterGeometryCases, unittest.TestCase):
    build_mode = 'image'


class TestRuntimeTeleconverterGeometry(TeleconverterGeometryCases, unittest.TestCase):
    build_mode = 'runtime'


if __name__ == '__main__':
    unittest.main()
