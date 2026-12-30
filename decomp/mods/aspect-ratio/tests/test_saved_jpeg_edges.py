"""The JPEG edge assertion must reject encoded green rows, including short runs."""
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

import numpy as np
from PIL import Image

from decomp.mods.aspect_ratio.tests.capture_edges import check_saved_edge


class SavedJPEGEdgeTests(unittest.TestCase):
    def test_clean_gray_and_green_photos_have_no_isolated_edge(self):
        with TemporaryDirectory() as directory:
            path = Path(directory) / 'saved.jpg'
            for color in ((128, 128, 128), (20, 150, 20)):
                Image.new('RGB', (640, 64), color).save(path, quality=95, subsampling=1)
                self.assertEqual(check_saved_edge(path)['green_edge_pixels'], 0)

    def test_green_first_rows_fail_after_jpeg_encoding_and_disk_save(self):
        with TemporaryDirectory() as directory:
            path = Path(directory) / 'saved.jpg'
            for width in (16, 640):
                with self.subTest(strip_width=width):
                    pixels = np.full((64, 640, 3), 128, dtype=np.uint8)
                    # Packed Y=Cb=Cr=0 decodes as green. The regression oracle
                    # must reject that color in a partial or full top strip.
                    pixels[:2, :width] = (0, 135, 0)
                    Image.fromarray(pixels).save(path, quality=95, subsampling=1)
                    with self.assertRaisesRegex(AssertionError, 'Green strip in saved JPEG'):
                        check_saved_edge(path)


if __name__ == '__main__':
    unittest.main()
