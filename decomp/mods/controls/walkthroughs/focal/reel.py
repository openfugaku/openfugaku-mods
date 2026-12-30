"""The release's Controls and system reel (tools/walkthroughs/release-heroes.json) turns the exposure compensation dial.
A body without that dial is not offered it."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_capability


@needs_capability('control:exposure_compensation_dial')
@walkthrough('Assign ASPECT RATIO to the EV dial and turn it', role='test')
def controls(camera, guide):
    raise AssertionError('A body with the dial runs the shared guide (../reel.py)')
