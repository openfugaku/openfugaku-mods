"""ERASE and PROTECT frame screens show the photo, as stock's do.

Stock's PLAYBACK MENU > ERASE > FRAME, SELECTED FRAMES and PROTECT > FRAME
draw their question or selection over the played photo, and BACK returns to
the playback display. GL's frame screen keeps the photo under its title and
key legend, and BACK with nothing marked leaves the menu for playback.
"""
from io import BytesIO

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files

from .confirmations import _open_frames, _wait_frame, two_photos, _two_photos

# The picture between the title and the key legend, in scanout pixels of the
# 720x480 LCD frame.
BODY = (120, 90, 600, 380)
SETTLE = 60_000_000


def _body(camera, name):
    import numpy as np
    from PIL import Image
    # The published state leads the scanout by a few frames.
    camera.board.run(SETTLE)
    frame = camera.board.scanout(1, png=True)
    assert frame is not None, 'no LCD frame'
    (camera.output / (name + '.png')).write_bytes(frame.png)
    image = Image.open(BytesIO(frame.png)).convert('RGB').resize((720, 480))
    return np.asarray(image.crop(BODY)).astype(int)


def _matches_photo(camera, photo, name):
    import numpy as np
    shown = _body(camera, name)
    return float(np.abs(shown - photo).mean()), float(shown.std())


def _check(camera, guide, key, option, label):
    camera.press('back', navigation=True)
    camera.wait_until(lambda: camera.focalized_ui_menu.closed(camera.board),
                      'the playback display', seconds=15, track_frames=False)
    photo = _body(camera, label + ' playback')
    _open_frames(camera, key, option)
    _wait_frame(camera, 1, label + ' on the second photo')
    difference, spread = _matches_photo(camera, photo, label)
    guide.report.setdefault('frames', {})[label] = dict(difference=difference, spread=spread)
    with guide.step(label + ' shows the photo under its title'):
        assert spread > 20 and difference < 24, (difference, spread)
    camera.press('back', navigation=True)
    camera.wait_until(lambda: camera.focalized_ui_menu.closed(camera.board),
                      'playback after BACK', seconds=15, track_frames=False)
    with guide.step('BACK from ' + label + ' returns to playback'):
        assert camera.focalized_ui_menu.closed(camera.board)
        difference, _ = _matches_photo(camera, photo, label + ' after BACK')
        assert difference < 24, difference
    camera.press('menu', navigation=True)


@card_files(two_photos())
@walkthrough('ERASE and PROTECT frame screens show the photo; BACK returns to playback')
def frames_photo(camera, guide):
    _two_photos(camera)
    _check(camera, guide, 0xb3, 1, 'ERASE FRAME')
    _check(camera, guide, 0xb3, 2, 'ERASE SELECTED FRAMES')
    _check(camera, guide, 0xb7, 0, 'PROTECT FRAME')
