"""A shared shooting story with separately applicable metering and zoom chapters."""
from fujimod.walkthroughs import ref, walkthrough

from tools.walkthroughs.applicability import needs_built, needs_linked
from tools.walkthroughs.developed_effects import ASPECT_INDEX, choose_quality, quality_row
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice, assert_recording, photo_dimensions
from tools.walkthroughs.heroes import scenario
from tools.walkthroughs.input_settings import input_setting
from tools.walkthroughs.reels import Reel, playback_scene, set_choice, walk_choice
from tools.walkthroughs.teleconverter import FOCAL_LENGTH, applied

ASPECT = ref(menu='shape_aspect_item')
PHOTOMETRY = ref(menu='ui_shooting_menu_node', key=0x14)
XPAN = ASPECT_INDEX['65:24']


@still_capture_inputs
@walkthrough('Shoot and review a 65:24 FINE photo', role='test')
def shooting(camera, guide):
    """Set the shared panoramic framing, then capture and review the result."""
    reel = Reel(guide)
    camera.prepare_still_capture()
    with reel.navigate():
        camera.set_focus_mode('mf')
        camera.set_display_level('standard')
        playback_scene(camera, guide, '110.webp', 'Trees on the horizon at sunset')
        choose_quality(camera, guide, 'FINE', 0, 1, raw_format=0)
        camera.return_to_shooting()
    with scenario(guide, 'reel-wide-playback'):
        reel.title('shape-aspect', 'shooting-menu--shape-aspect--aspect-ratio')
        with reel.hold('View the landscape before changing the frame', seconds=1.4):
            assert_recording(camera, ASPECT_INDEX['3:2'])
        if ASPECT.menu in camera.symbols:
            with reel.navigate():
                camera.select_menu_item(ref(menu='shape_item'))
            reel.frame(1.3)
            walk_choice(camera, reel, ASPECT, XPAN, '65:24')
        else:
            # The X-T20 adds the ratios to stock's own ASPECT RATIO list.
            apply_menu_choice(camera, guide, ASPECT.menu, XPAN, '65:24')
        with reel.follow():
            camera.return_to_shooting()
        with reel.hold('View the 65:24 frame in live view'):
            assert_recording(camera, XPAN)

        with reel.navigate():
            camera.half_press_shutter()

        with reel.wait(shutter=True):
            photo = camera.take_photo()
            dimensions = photo_dimensions(camera, XPAN)[0]
            assert tuple(photo['dimensions']) == dimensions
        with reel.navigate():
            playback = camera.enter_playback(photo)
        with reel.hold('Review the 65:24 photo', seconds=2.4):
            assert playback['path'] == photo['path']
            assert tuple(playback['dimensions']) == dimensions
    with reel.navigate():
        if not hasattr(camera, 'osd_plane'):  # X-Processor Pro: return_to_shooting leaves PLAY itself.
            camera.press('play', navigation=True, capture=False)
        camera.return_to_shooting()


@needs_built('highlight-meter')
@needs_linked('highlight_picker')
@still_capture_inputs
@walkthrough('Set HIGHLIGHT photometry in the shooting menu', start_from=shooting, role='test')
def highlight(camera, guide):
    """Use the Highlight Meter feature where the release build includes it."""
    reel = Reel(guide)
    camera.return_to_shooting()
    reel.title('metering', 'shooting-menu--photometry')
    set_choice(camera, reel, PHOTOMETRY, 3, 'HIGHLIGHT')
    with reel.hold('PHOTOMETRY shows HIGHLIGHT'):
        picker = camera.inventory.native_settings[camera.symbols['highlight_picker']]
        assert camera.word(picker['value_address']) == 3


@needs_built('raw-teleconverter')
@still_capture_inputs
@walkthrough('Shoot and review a 50mm teleconverted 65:24 FINE+RAW photo',
             start_from=shooting, role='test')
def raw_teleconverter(camera, guide):
    """Exercise the zoomed RAW capture on builds with RAW Teleconverter."""
    reel = Reel(guide)
    camera.return_to_shooting()
    reel.title('image-size-and-image-quality', 'shooting-menu--image-quality')
    set_choice(camera, reel, quality_row(camera), 2, 'FINE+RAW')
    with reel.hold('IMAGE QUALITY shows FINE+RAW'):
        assert (input_setting(camera, 'quality'), input_setting(camera, 'ccd_raw')) == (1, 2)
    reel.title('the-digital-teleconverter', 'shooting-menu--digital-tele-conv')
    set_choice(camera, reel, FOCAL_LENGTH, 2, '50mm')
    with reel.navigate():
        camera.return_to_shooting()
        camera.half_press_shutter()
    with reel.hold('View the 50mm frame in live view'):
        assert_recording(camera, XPAN)
        assert applied(camera, 2)
        assert input_setting(camera, 'ccd_raw') == 2
    with reel.wait(shutter=True):
        photo = camera.take_photo()
        upscale = ('FM_teleconverter_upscale' in camera.symbols
                   and camera.word('FM_teleconverter_upscale') != 0)
        dimensions = (4896, 1808) if upscale else (2736, 1008)
        assert tuple(photo['dimensions']) == dimensions
    with reel.navigate():
        playback = camera.enter_playback(photo)
    raw_path = photo['path'][:-4] + '.RAF'
    assert camera.card_file(raw_path).startswith(b'FUJIFILMCCD-RAW '), raw_path
    with reel.hold('Review the zoomed 65:24 photo', seconds=1.5):
        assert playback['path'] == photo['path']
        assert tuple(playback['dimensions']) == dimensions
