"""A stock movie must start, stop and produce a decoded guest-written file."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import stock_movie
from tools.walkthroughs.stock.checks import check, plan
from tools.walkthroughs.stock.native import require_method


@stock_movie
@walkthrough('Record a movie')
def record_movie(camera, guide):
    plan(guide, ['record', 'decode'])
    camera.prepare_movie_capture()
    with check(guide, 'record'), guide.step('Record a movie'):
        camera.start_scene()
        movie = require_method(camera, 'take_movie')(seconds=1)
        assert movie['bytes'] > 0 and movie['duration_seconds'] > 0
        assert movie['frames'] > 0 and movie['width'] > 0 and movie['height'] > 0
    with check(guide, 'decode'), guide.step('Check the recorded movie'):
        shown = require_method(camera, 'observe_recorded_movie')(movie)
        assert shown['decoded_frames'] == movie['frames']
        assert tuple(shown['dimensions']) == (movie['width'], movie['height'])
