"""The release smoke's photo check on X-Processor 5 bodies, with the Focalized UI app installed.

`fujimod/photo/picture_playback` belongs to the `fujimod` mod (FUJIMOD SET-UP), which is not
built for an X-Processor 5 body yet, so the runner leaves it out there. A body declares this guide
as its replacement in tools/walkthroughs/release-smoke.json (`release_guides`); the steps are the
same (tools/walkthroughs/stock/capture.py)."""
from fujimod.walkthroughs import walkthrough

from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.stock import capture


@needs_built('lib-menu-projection/xp5')
@still_capture_inputs
@walkthrough('Record a picture and review it in playback with the app installed', role='test')
def picture_playback(camera, guide):
    capture.picture_playback(camera, guide)
