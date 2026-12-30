"""Focal length captions and the actual saved center crop at every choice."""
from io import BytesIO

import numpy as np
from PIL import Image
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice, manual_focus, select_choice
from tools.walkthroughs.framing.size import choose_size
from tools.walkthroughs.menu_frames import gl_menu_style, gl_shown, no_stock_menu_frames
from tools.focalized_ui.drawn_text import drawn_texts
from tools.walkthroughs.framing.function import assign_function
from tools.walkthroughs.heroes import observe_options

from ._focal import remember_zoom, FOCAL_LENGTH, FOCAL_LENGTHS, QUALITY, applied, choose, wait_saved

OWNER = 'qfn_stock_teleconverter'
CROPS = ((4896, 3264), (3920, 2612), (2744, 1828))


@still_capture_inputs
@walkthrough('Prepare the focal length crop target', role='test')
def target(camera, guide):
    pixels = np.full((3264, 4896, 3), 32, dtype=np.uint8)
    pixels[1592:1672, 1648:3248] = 224
    pixels[1132:2132, 2408:2488] = 224
    with guide.fixture('Centered cross sensor input, unchanged between focal lengths'):
        camera.set_scene_rgb(4896, 3264, pixels.tobytes())
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    choose_size(camera, guide, 0)
    choose(camera, guide, QUALITY, 0, 'FINE')
    if 'shape_aspect_item' in camera.symbols:
        apply_menu_choice(camera, guide, 'shape_aspect_item', 4, '3:2')
    camera.return_to_shooting()


def assert_crop(payload, index, dimensions):
    with Image.open(BytesIO(payload)) as image:
        assert image.size == dimensions, (image.size, dimensions)
        pixels = np.asarray(image.convert('L'), dtype=float)
    target = pixels > (float(np.percentile(pixels, 10)) + float(pixels.max())) / 2
    rows, columns = np.nonzero(target)
    assert len(rows) > pixels.size // 100, 'Missing centered cross'
    for center, size in ((columns.mean(), dimensions[0]), (rows.mean(), dimensions[1])):
        assert abs(center - (size - 1) / 2) / size < .015, center
    width, height = CROPS[index]
    # The fixture's two 80-pixel bars overlap in one 80x80 square.
    expected = (1600 * 80 + 1000 * 80 - 80 * 80) / (width * height)
    fraction = float(target.mean())
    assert abs(fraction / expected - 1) < .15, (index, fraction, expected)
    return fraction


@still_capture_inputs
@remember_zoom
@walkthrough('Compare photographs at every DIGITAL FOCAL LENGTH', role='hero',
             feature='digital_focal_length', hero=FOCAL_LENGTH, start_from=target)
def focal_length(camera, guide):
    assign_function(camera, guide, OWNER)
    for index in (1, 2, 0):
        with no_stock_menu_frames(camera, 'DIGITAL FOCAL LENGTH'):
            camera.open_menu_item(FOCAL_LENGTH)
            with guide.step('Choose ' + FOCAL_LENGTHS[index]):
                select_choice(camera, index)
                if gl_menu_style(camera):
                    # The option's caption is a drawn text of the open list;
                    # the row's value stays the committed one until MENU/OK.
                    shown = [*gl_shown(camera), *drawn_texts(camera.board, camera.symbols)]
                    assert FOCAL_LENGTHS[index] in shown, shown
            camera.press('menu')
        camera.return_to_shooting()
        # The stock row's own Fn sheet lists the same three choices; each
        # commit through it is what the option check below reads.
        for choice in ((index + 1) % 3, index):
            camera.open_function_picker(camera.symbols['x70_qfn_fn_view'])
            with guide.step('Fn DIGITAL FOCAL LENGTH: ' + FOCAL_LENGTHS[choice]):
                select_choice(camera, choice)
                observe_options(camera, guide, camera.inventory.items[camera.symbols[OWNER]]['identity'])
            camera.press('menu')

        def verify(camera, guide):
            camera.return_to_shooting()
            wait_saved(camera, index)
            with guide.step('Photograph at ' + FOCAL_LENGTHS[index]):
                assert applied(camera, index)
                photo = camera.take_photo()
                native = camera.word('FM_teleconverter_upscale') == 0
                dimensions = ((4896, 3264), (3920, 2608), (2736, 1824))[index] if native else (4896, 3264)
                fraction = assert_crop(camera.photo_store.get(photo['path']).payload, index, dimensions)
                guide.report.setdefault('focal_length_crops', []).append(
                    dict(index=index, fraction=fraction, path=photo['path']))
            with guide.step('View the saved crop'):
                assert camera.enter_playback(photo)['path'] == photo['path']
            with guide.step('Show photo information'):
                assert camera.show_photo_information()['dimensions'] == photo['dimensions']
            camera.half_press_shutter()

        camera.verify_option(OWNER, index, verify)
        camera.return_to_shooting()
