"""Automatic review must retain the crop of the shot just saved."""
from hashlib import sha256

import numpy as np

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.size import choose_size
from tools.walkthroughs.framing.memory import compose_live_view, main_canvas, main_image
from tools.walkthroughs.framing.review import assert_review_colors
from tools.walkthroughs.framing.review_state import read_review_setting
from tools.walkthroughs.framing.outcomes import (
    ASPECTS, apply_menu_choice, assert_playback, image_size, manual_focus,
    visible_photo_bounds,
)
from tools.walkthroughs.navigation import select_value
from tools.walkthroughs.target import stock_setting_row
from tools.walkthroughs.framing.preview import _captured_osd


# Stock's own aspect ratios: it lays the review out for them.
NATIVE_CLIPS = ('3:2', '16:9', '1:1')


def _review_row(firmware):
    """SCREEN SET-UP > IMAGE DISP., looked up when a guide runs: discovery
    imports this module for bodies whose stock menu files it elsewhere."""
    screen = stock_setting_row('ui_setup_menu_node', 'UI_SETP_REC_SHOW', firmware=firmware)
    return stock_setting_row(screen, 'UI_SETP_REC_VIEW', firmware=firmware)


def _review(camera, guide, aspect):
    def assert_review_setting(stage):
        guide.report.setdefault('review_setting', []).append(dict(stage=stage,
            **read_review_setting(camera)))
        assert guide.report['review_setting'][-1]['profile'] == 0
        assert guide.report['review_setting'][-1]['input'] == 0x97
    camera.prepare_still_capture()
    manual_focus(camera, guide)
    if image_size(camera) != 0:
        choose_size(camera, guide, 0)
    # SCREEN SET-UP > IMAGE DISP., by the stock settings they open: keys and
    # menu codes are per body (X70 0x79 / code 0x58, X100T 0x7c / 0x51).
    review = _review_row(camera.catalog.firmware_id)
    with guide.step(t'Choose {review.path()}'):
        camera.select_menu_item(review)
    camera.open_menu_item(review)
    with guide.step('Choose 1.5 SEC'):
        # IMAGE DISP.'s stock keys at 0xa93d8c are 0, 3, 2, 5:
        # CONTINUOUS, 1.5 SEC, 0.5 SEC, OFF.
        select_value(camera, 3, cursor_wait=camera.catalog.firmware_id != 'x70-110')
    camera.press('menu')
    # The native input copy keeps review disabled while SET-UP is open.
    # Observe the saved choice after the ordinary REC transition applies it.
    camera.return_to_shooting()
    assert_review_setting('after menu and shooting return')
    selected = ASPECTS[aspect]
    apply_menu_choice(camera, guide, 'shape_aspect_item', aspect, selected.label)
    camera.return_to_shooting()
    assert_review_setting('after shooting return')
    with guide.step(f'Press the shutter to take a {selected.label} photo'):
        photo = camera.take_photo()
        assert tuple(photo['dimensions']) == selected.dimensions[0]
    assert_review_setting('after capture')
    # UILIB_SUB_SCR_POSTVIEW and its EVF variant: 158/159 on the X70,
    # 173/174 on the X100T, by the body's scene names.
    from tools.bringup.locators.corpus import Corpus
    from tools.bringup.locators.menu_scenes import names
    scenes = names(Corpus(camera.catalog.firmware_id))
    review_pages = (scenes['UILIB_SUB_SCR_POSTVIEW'], scenes['UILIB_SUB_SCR_POSTVIEW_EVF_H'])
    camera.wait_until(lambda: camera.render_probe()['current_page'] in review_pages
                      and main_image(camera, pixels=False) is not None,
                      'automatic review after the saved JPEG', seconds=15)
    with guide.step('View the automatic review'):
        page = camera.render_probe()['current_page']
        assert page in review_pages, ('Automatic review is not visible', page)
    osd = _captured_osd(camera).image()
    shown = compose_live_view(camera, osd)
    pixels = np.asarray(shown.image).copy()
    overlay = np.asarray(osd)
    # Exclude review captions from the scene measurement. Opaque black crop
    # bars remain in the measured image, including their actual boundaries.
    pixels[(overlay[:, :, 3] > 0) & (overlay[:, :, :3].max(axis=2) >= 8)] = 0
    bounds = visible_photo_bounds(pixels, photo['dimensions'], black_level=8)
    x, y, width, height = bounds
    if selected.label not in NATIVE_CLIPS:
        # The bars' OSD follows the photo; the display's own clip arrives with it.
        clip = shown.state['clip_rectangle']
        assert max(abs(a - b) for a, b in zip((clip['x'], clip['y'], clip['width'], clip['height']), bounds)) <= 2, (
            'The display does not clip the reviewed photo', clip, bounds)
    review_pixels = np.asarray(shown.main)[y:y+height, x:x+width].copy()
    camera.guide.report.setdefault('postshot_review_checks', []).append(dict(
        jpeg_sha256=sha256(camera.photo_store.get(photo['path']).payload).hexdigest(), page=page,
        dimensions=photo['dimensions'], visible_scene_bounds=bounds,
        main=shown.state))
    with guide.step('Press PLAY to view the saved photo'):
        camera.enter_playback(photo)
    assert_playback(camera, photo, selected.dimensions[0])
    playback_pixels = np.asarray(main_canvas(main_image(camera)))
    x, y, width, height = visible_photo_bounds(playback_pixels, photo['dimensions'])
    colors = assert_review_colors(review_pixels,
        playback_pixels[y:y+height, x:x+width])
    camera.guide.report['postshot_review_checks'][-1]['colors'] = colors
    with guide.step('Press DISP/BACK to show photo information'):
        information = camera.show_photo_information()
        assert information['info_display'] is True
        assert tuple(information['dimensions']) == selected.dimensions[0]
    assert_playback(camera, photo, selected.dimensions[0])


def _review_guide(index):
    @still_capture_inputs
    @walkthrough(f'Review a {ASPECTS[index].label} shot')
    def review(camera, guide):
        _review(camera, guide, index)
    review.walkthrough_factory = True
    return review


for _index, _aspect in enumerate(ASPECTS):
    _name = 'panoramic' if _aspect.label == '65:24' else 'ratio_' + _aspect.label.replace(':', '_').replace('.', '_')
    globals()[_name] = _review_guide(_index)
