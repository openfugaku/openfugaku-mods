"""Real JPEG output with independently saved teleconverter preferences."""
from io import BytesIO
import json

from PIL import Image
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice
from tools.walkthroughs.framing.size import choose_size
from ._focal import FOCAL_LENGTH, FOCAL_LENGTHS, QUALITY, QUALITIES, SETTINGS, choose


def _capture(camera, guide, zoom, size, aspect, expected, upscale, remember, quality):
    camera.set_focus_mode('mf')
    camera.prepare_still_capture()
    camera.wait_until(lambda: camera.word('focal_length_loaded') == 1,
                      'teleconverter settings loaded', seconds=10)
    assert camera.word('FM_teleconverter_remember') == remember
    assert camera.word('FM_teleconverter_upscale') == upscale
    choose_size(camera, guide, size)
    choose(camera, guide, QUALITY, quality, QUALITIES[quality])
    apply_menu_choice(camera, guide, 'shape_aspect_item', aspect,
                      {1: '65:24', 3: '16:9', 4: '3:2', 5: '4:3', 8: '1:1'}[aspect])
    choose(camera, guide, FOCAL_LENGTH, zoom, FOCAL_LENGTHS[zoom])
    camera.return_to_shooting()
    with guide.step(f'Take a teleconverter {QUALITIES[quality]} photo'):
        photo = camera.take_photo()
        jpeg = camera.card_file(photo['path'])
        (camera.output / 'capture.jpg').write_bytes(jpeg)
        assert tuple(photo['dimensions']) == expected, (photo, expected)
        with Image.open(BytesIO(jpeg)) as image:
            assert image.size == expected
            exif = image.getexif().get_ifd(0x8769)
            dimensions = (exif.get(0xa002), exif.get(0xa003))
            assert dimensions == expected, (dimensions, expected)
        shift = camera.word('FM_teleconverter_output_shift')
        scale_x = camera.word('FM_teleconverter_output_scale_x')
        scale_y = camera.word('FM_teleconverter_output_scale_y')
        if not upscale:
            assert scale_x * (1 << shift) >= 4096
            assert scale_y * (1 << shift) >= 4096
        guide.report['teleconverter_output'] = dict(dimensions=expected, upscale=upscale,
            scale_x=scale_x, scale_y=scale_y, shift=shift, photo=photo['path'])
    with guide.step('View the saved photo'):
        shown = camera.enter_playback(photo)
        assert shown['path'] == photo['path']
    with guide.step('Show the saved image dimensions'):
        info = camera.show_photo_information()
        assert tuple(info['dimensions']) == expected


def _guide(zoom, size, aspect, expected, upscale, remember=False, quality=2, defaults=False):
    settings = json.dumps(dict(teleconverter=dict(remember_zoom=remember, upscale_jpeg=upscale))).encode()

    @card_files({SETTINGS: b'{}' if defaults else settings})
    @still_capture_inputs
    @walkthrough(f'Save {FOCAL_LENGTHS[zoom]} at {expected[0]} × {expected[1]}',
                 role='test', feature='digital_focal_length')
    def selected(camera, guide):
        _capture(camera, guide, zoom, size, aspect, expected, upscale, remember, quality)
    selected.walkthrough_factory = True
    return selected


native_35mm = _guide(1, 0, 4, (3920, 2608), False)
native_50mm = _guide(2, 0, 4, (2736, 1824), False)
medium_35mm = _guide(1, 1, 4, (3456, 2304), False)
small_50mm = _guide(2, 2, 4, (2496, 1664), False)
panoramic_35mm = _guide(1, 0, 1, (3920, 1448), False)
# Aspect cropping follows native JPEG alignment: round(2608 × 4/3 to 16) = 3472.
four_three_35mm = _guide(1, 0, 5, (3472, 2608), False)
upscaled_50mm = _guide(2, 0, 4, (4896, 3264), True)

# Both preference defaults, all four combinations, and the JPEG-only encoder.
defaults_35mm = _guide(1, 0, 4, (3920, 2608), False, defaults=True)
remember_native_35mm = _guide(1, 0, 4, (3920, 2608), False, remember=True)
remember_upscaled_50mm = _guide(2, 0, 4, (4896, 3264), True, remember=True)
jpeg_only_35mm = _guide(1, 0, 4, (3920, 2608), False, quality=0)

# Stock aspect paths must compose with native-size output as well.
# The stock 16:9 sampling window rounds down to 2200 native encoder lines.
widescreen_35mm = _guide(1, 0, 3, (3920, 2200), False)
square_35mm = _guide(1, 0, 8, (2608, 2608), False)
