"""Resize and crop a shaped JPEG from Focalized UI's playback menu.

Stock RESIZE stretches every photo to a fixed 3:2, 16:9 or 1:1 size and
offers only 640 for a size its table lacks; stock CROP refuses such a size.
On EXR II, lib/shaped-capture looks a FujiMod crop up as the stock L/M/S
frame it keeps one edge of, and RESIZE keeps that edge and scales the
other, so the result is the size the crop has when shot at the requested
size.
"""
from fujimod.walkthroughs import walkthrough
from PIL import Image, ImageChops, ImageStat
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import ASPECTS, apply_menu_choice, manual_focus, photograph

from ._playback import Playback, screen_on_failure

SIZE_INDEX = {'M': 1, 'S': 2}
# 640 keeps the 768 edge of the 3:2 768x512 output.
VGA = {1: (768, 280), 2: (768, 328), 5: (688, 512)}


def _shoot(camera, guide, aspect):
    selected = ASPECTS[aspect]
    camera.prepare_still_capture()
    manual_focus(camera, guide)
    apply_menu_choice(camera, guide, 'shape_aspect_item', aspect, selected.label)
    camera.return_to_shooting()
    camera.set_display_level('standard')
    photograph(camera, guide, aspect)
    return guide.report['photos'][-1]['files'][0]


def _resize(camera, guide, aspect, size):
    selected = ASPECTS[aspect]
    expected = VGA[aspect] if size == '640' else selected.dimensions[SIZE_INDEX[size]]
    source = _shoot(camera, guide, aspect)
    with guide.step(f'Resize the {selected.label} photo to {size}'), screen_on_failure(camera, 'resize'):
        resized = Playback(camera, source).resize(size)
        assert (resized['width'], resized['height']) == expected, (resized, expected)
    # Proportional, not stretched: the saved pixels match a plain downscale.
    original = camera.photo_store.get(source['path']).draft256()
    output = camera.photo_store.get(resized['path']).draft256()
    reference = original.resize(output.size, Image.LANCZOS)
    difference = ImageStat.Stat(ImageChops.difference(reference, output)).mean
    assert max(difference) < 8, difference
    guide.report['resize'] = dict(source=source['path'], size=size, photo=resized,
                                  mean_difference=difference)


@needs_built('focalized-ui')
@still_capture_inputs
@walkthrough('Resize a 65:24 photo to S without stretching it')
def panoramic_s(camera, guide):
    _resize(camera, guide, 1, 'S')


@needs_built('focalized-ui')
@still_capture_inputs
@walkthrough('Resize a 4:3 photo to M without stretching it')
def ratio_4_3_m(camera, guide):
    _resize(camera, guide, 5, 'M')


@needs_built('focalized-ui')
@still_capture_inputs
@walkthrough('Resize a 65:24 photo to M without stretching it')
def panoramic_m(camera, guide):
    _resize(camera, guide, 1, 'M')


@needs_built('focalized-ui')
@still_capture_inputs
@walkthrough('Resize a 65:24 photo to 640 without stretching it')
def panoramic_640(camera, guide):
    _resize(camera, guide, 1, '640')


@needs_built('focalized-ui')
@still_capture_inputs
@walkthrough('Resize a 2.35:1 photo to M without stretching it')
def scope_m(camera, guide):
    _resize(camera, guide, 2, 'M')


@needs_built('focalized-ui')
@still_capture_inputs
@walkthrough('Crop a 65:24 photo')
def panoramic_crop(camera, guide):
    source = _shoot(camera, guide, 1)
    with guide.step('Crop the 65:24 photo and store the JPEG'), screen_on_failure(camera, 'crop'):
        cropped = Playback(camera, source).crop()
        # CROP stores a 3:2 region inside the 4896x1808 photo.
        width, height = cropped['width'], cropped['height']
        assert 0 < width <= 4896 and 0 < height <= 1808 and width * 2 == height * 3, cropped
    guide.report['crop'] = dict(source=source['path'], photo=cropped)
