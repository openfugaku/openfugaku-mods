"""Native menu availability for FILM BORDERS and NEGATIVE."""

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.still_effect_availability import assert_capture_modes


@still_capture_inputs
@walkthrough('Show film effects only in applicable capture modes', role='test')
def still_effect_availability(camera, guide):
    assert_capture_modes(camera, guide, ('FILM BORDERS', 'NEGATIVE'), image_effects=True)
