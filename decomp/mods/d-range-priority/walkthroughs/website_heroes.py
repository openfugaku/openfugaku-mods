"""One D RANGE PRIORITY choice, applied and photographed."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import camera_settings, still_capture_inputs
from tools.walkthroughs.framing.exposure import manual_exposure
from tools.walkthroughs.photos import keep_photo
from . import priority


@still_capture_inputs
@camera_settings(iso='16', dynamic_range='dr100', highlight_tone='1', shadow_tone='3')
@walkthrough('Apply D RANGE PRIORITY STRONG and photograph it', role='hero',
             hero=priority.PRIORITY)
def d_range_priority(camera, guide):
    # The user settings STRONG combines come from the declared boot state:
    # ISO 800, DR100, H +1 and S -1 are stored before the first instruction,
    # so no menu opens for them and stock's ISO screen never appears.
    camera.set_focus_mode('mf')
    camera.prepare_still_capture()
    manual_exposure(camera, guide, iso=None)
    with guide.step('User settings: DR100, H +1, S -1'):
        assert priority.stock(camera) == (1, 1, 3), priority.stock(camera)
    priority.choose(camera, guide, 3)

    def verify(camera, guide):
        camera.return_to_shooting()
        assert priority.stock(camera) == (3, 4, 4), priority.stock(camera)
        assert camera.word('d_range_priority') == 3
        photo = camera.take_photo()
        keep_photo(camera, photo, 'STRONG')
        camera.enter_playback(photo)
        with guide.step('View the STRONG photograph'):
            assert camera.session.sample(False)['ui']['mode'] == 4
        camera.half_press_shutter()
        camera.return_to_shooting()
    camera.verify_option('d_range_priority_item', 3, verify)
