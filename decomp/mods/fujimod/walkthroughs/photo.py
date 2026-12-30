"""One still from the shutter, then the same file in playback: the release
smoke photo check runs on every body's exact bundle."""
from fujimod.walkthroughs import walkthrough

from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.stock import capture


@still_capture_inputs
@walkthrough('Record a picture and review it in playback')
def picture_playback(camera, guide):
    capture.picture_playback(camera, guide)
