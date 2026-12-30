"""Play the same movie just recorded, with native decoding and display proof."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import stock_movie
from tools.walkthroughs.stock.checks import check, plan
from tools.walkthroughs.stock.native import require_method


@stock_movie
@walkthrough('Play back a movie')
def playback_movie(camera, guide):
    plan(guide, ['record', 'play', 'pause', 'stop'])
    camera.prepare_movie_capture()
    with check(guide, 'record'), guide.step('Record a movie'):
        camera.start_scene()
        movie = require_method(camera, 'take_movie')(seconds=1)
        assert movie['frames'] > 0
    with check(guide, 'play'), guide.step('Play the movie'):
        shown = require_method(camera, 'enter_movie_playback')(movie)
        assert shown['path'] == movie['path']
        assert shown['decoded_frames'] > 0 and shown['displayed_frames'] > 0
    with check(guide, 'pause'), guide.step('Pause the movie'):
        paused = require_method(camera, 'pause_movie_playback')()
        assert paused['paused']
    with check(guide, 'stop'), guide.step('Stop the movie'):
        stopped = require_method(camera, 'stop_movie_playback')()
        assert stopped['stopped']
