"""Native RAW capture, conversion, saved JPEG and playback of that conversion."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.stock.checks import check, plan
from tools.walkthroughs.stock.native import require_method
from tools.walkthroughs.stock.capture import prepare


@still_capture_inputs
@walkthrough('Develop a RAW picture')
def develop_raw(camera, guide):
    plan(guide, ['capture-raw', 'convert', 'playback'])
    with check(guide, 'capture-raw'):
        prepare_raw = getattr(camera, 'prepare_raw_capture', None)
        if prepare_raw is None:
            prepare(camera, guide)
        else:
            with guide.step('Prepare RAW capture'):
                prepare_raw()
        with guide.step('Record a RAW picture'):
            raw = require_method(camera, 'take_raw_photo')()
            assert raw['bytes'] > 0 and raw['width'] > 0 and raw['height'] > 0
    with check(guide, 'convert'), guide.step('Develop the RAW picture'):
        photo = require_method(camera, 'develop_raw_photo')(raw)
        assert (photo['width'], photo['height']) == (raw['width'], raw['height'])
        from tools.walkthroughs.photos import saved_photos
        assert photo['path'] in saved_photos(camera.board, strict=True)
    with check(guide, 'playback'), guide.step('View the developed picture'):
        shown = camera.enter_playback(photo)
        assert shown['path'].upper() == photo['path'].upper()
        assert tuple(shown['dimensions']) == (photo['width'], photo['height'])
