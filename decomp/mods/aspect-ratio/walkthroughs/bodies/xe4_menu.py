"""X-E4 2.01: I.Q. > ASPECT RATIO in the Focal menu, every value through the keypad.

The X-E4 compiles the X-T3's Focal page and the same row, so the X-T3 guide's steps and checks run
here unchanged through the shared published-state navigation. The photograph guide is this body's own: the row can hold
an aspect the shooting task never received."""
from importlib import import_module
from io import BytesIO

from PIL import Image

from emulator.viewer.xt3_511 import focal_nav as nav
from fujimod._native.emulator import NativeError
from fujimod.walkthroughs import walkthrough
from tools.emulator.prepare.card import InvalidFile
from tools.walkthroughs.fixtures import still_capture_inputs

shared = import_module('decomp.mods.aspect-ratio.walkthroughs.bodies.xt3_menu')
# The camera's own aspects besides 3:2, by ASPECT RATIO row, and the JPEG size stock saves for each at IMAGE SIZE L.
NATIVE_SIZES = {'16:9': (4, (6240, 3512)), '1:1': (9, (4160, 4160))}


@walkthrough('Choose ASPECT RATIO on the X-E4', role='test')
def aspect_ratio_row(camera, guide):
    shared.aspect_ratio_row(camera, guide)


def _jpeg_size(camera, path):
    """The saved JPEG's size, or None while stock is still writing the file."""
    try:
        jpeg = camera.card_file(path)
    except (InvalidFile, NativeError):
        return None
    if not jpeg or not jpeg.endswith(b'\xff\xd9'):
        return None
    with Image.open(BytesIO(jpeg)) as image:
        return image.size


@still_capture_inputs
@walkthrough('Photograph 16:9 and 1:1 on the X-E4', role='test')
def native_aspect_photographs(camera, guide):
    camera.prepare_still_capture()
    camera.start_scene()
    camera.set_focus_mode('mf')
    for aspect, (choice, size) in NATIVE_SIZES.items():
        nav.open_page(camera)
        nav.rail_to(camera, nav.tab_titles(camera).index('IMAGE QUALITY SETTING'))
        nav.open_picker(camera, 'ASPECT RATIO')
        nav.move_choice(camera, choice)
        caption = nav.choice_label(camera)
        assert caption.split()[0] == aspect, caption
        with guide.step(f'Choose ASPECT RATIO > {caption}'):
            nav.apply_choice(camera, choice)
        nav.wait_row_shows(camera, 'ASPECT RATIO', caption)
        nav.close_page(camera)
        with guide.step(f'Take a photograph at {aspect}'):
            path = camera.take_photo()['path']
        path = path[:-4] + '.JPG'
        saved = camera.wait_until(lambda: _jpeg_size(camera, path), f'{path} complete', instruction_limit=12_000_000_000)
        assert saved == size, (aspect, saved)
    assert camera.focal_health().error == 0
