"""Compare the compiled upload callback byte for byte with the original PNGs."""
import ctypes
import importlib.util
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

HERE = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location('fujimod_rle_generator', HERE / 'gen_rle_assets.py')
generator = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(generator)


class RleAssetsTests(unittest.TestCase):
    def test_compiled_descriptors_decode_every_pixel_after_deferred_submission(self):
        # Compile maintained C and actual generated descriptors. The callback is
        # deliberately invoked after all submissions, in alternating brand/glyph
        # order, using one workspace. No Python decoder stands in for the C.
        with tempfile.TemporaryDirectory(prefix='fujimod-rle-') as directory:
            out = Path(directory)
            for name, text in generator.sources().items():
                (out / name).write_text(text)
            library = out / 'rle.dylib'
            subprocess.run([shutil.which('cc') or 'cc', '-shared', '-fPIC',
                '-I' + str(out), '-I' + str(HERE.parent / 'include'),
                '-I' + str(HERE.parent / 'lib/osd-image/include'),
                '-I' + str(HERE.parent / 'lib/osd-raster/include'),
                str(HERE / 'rle.c'), str(out / 'fujimod_assets.generated.c'),
                '-o', str(library)], check=True, capture_output=True)
            module = ctypes.CDLL(str(library))
            draw = ctypes.CFUNCTYPE(None, ctypes.POINTER(ctypes.c_uint), ctypes.c_uint,
                                   ctypes.c_uint, ctypes.c_void_p)
            class Raster(ctypes.Structure):
                _fields_ = [('draw', draw), ('data', ctypes.c_void_p)]
            brand = Raster.in_dll(module, 'fujimod_brand_raster')

            images = list(generator.images())
            glyphs = (Raster * (len(images) - 1)).in_dll(module, 'fujimod_glyph_rasters')
            workspace = (ctypes.c_uint * (max(w*h for _, w, h, _ in images) + 1))()
            queued = [(brand, images[0])]
            for index, image in enumerate(images[1:]):
                queued += [(glyphs[index], image), (brand, images[0])]
            for raster, (name, width, height, expected) in queued:
                workspace[width * height] = 0x12345678
                raster.draw(workspace, width, height, raster.data)
                self.assertEqual(bytes(workspace)[:width * height * 4], expected, name)
                self.assertEqual(workspace[width * height], 0x12345678, name)

    def test_run_counts_split_at_255_without_changing_pixels(self):
        pixel = bytes((0, 255, 127, 1))
        self.assertEqual(generator.encode(pixel * 600),
                         bytes([255]) + pixel + bytes([255]) + pixel + bytes([90]) + pixel)


if __name__ == '__main__':
    unittest.main()
