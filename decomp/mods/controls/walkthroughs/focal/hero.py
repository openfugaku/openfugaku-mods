"""The release's Unlocked controls flow (tools/walkthroughs/release-heroes.json) assigns actions to the exposure
compensation dial. A body without that dial is not offered it; its own controls' rows are walked by its `bodies` guide."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_capability


@needs_capability('control:exposure_compensation_dial')
@walkthrough('Assign ASPECT RATIO to the EV dial and change the framing', role='test', feature='unlocked_controls')
def ev_dial(camera, guide):
    raise AssertionError('A body with the dial runs the shared guide (../hero.py)')
