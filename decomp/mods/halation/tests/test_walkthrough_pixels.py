"""Host regressions for saved-JPEG measurements; no emulator execution."""
from importlib.util import module_from_spec, spec_from_file_location
from io import BytesIO
from pathlib import Path
from unittest import TestCase, mock

import numpy as np
from PIL import Image

from tools.walkthroughs.photo_evidence import PhotoStore
from tools.walkthroughs.target import selected


class JpegPlaneTests(TestCase):
    def test_neutral_light_preserves_stored_chroma_in_dark_jpeg(self):
        path = Path(__file__).resolve().parents[1]/'walkthroughs/shooting_menu.py'
        spec = spec_from_file_location('halation_shooting_pixels', path)
        shooting = module_from_spec(spec)
        with selected('x70-110', ('halation',)):
            spec.loader.exec_module(shooting)
        decoded, through_rgb = [], []
        for y in (8, 16):
            # Both JPEGs have identical chroma, as NEUTRAL guarantees. At
            # Y=8 the blue channel lies outside RGB's representable range.
            planes = np.full((64, 64, 3), (y, 160, 128), np.uint8)
            output = BytesIO()
            Image.fromarray(planes, 'YCbCr').save(output, format='JPEG', quality=95)
            data = output.getvalue()
            camera = mock.Mock(photo_store=PhotoStore())
            camera.card_file.return_value = data
            with mock.patch.multiple(shooting, WIDTH=64, HEIGHT=64):
                photo = {'path': 'lamp.JPG'}
                decoded.append(shooting._planes(camera, photo))
                camera.card_file.assert_called_once_with(photo['path'])
                camera.card_file.reset_mock()
                camera.photo_store.accept(photo['path'], data)
                np.testing.assert_array_equal(shooting._planes(camera, photo), decoded[-1])
                camera.card_file.assert_not_called()
            with Image.open(BytesIO(data)) as image:
                through_rgb.append(np.asarray(image.convert('YCbCr'), dtype=float))
        np.testing.assert_array_equal(decoded[0][..., 1:], decoded[1][..., 1:])
        np.testing.assert_array_equal(decoded[1][..., 0]-decoded[0][..., 0], 8)
        # The old RGB round trip reports a color change from neutral light.
        self.assertGreater(np.abs(through_rgb[1][..., 1:]-through_rgb[0][..., 1:]).max(), 1)
