"""The complete grain strength card, including its ISO-dependent AUTO choice."""
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import manual_focus
from . import auto, shooting_menu as menu


@still_capture_inputs
@walkthrough('Prepare the camera for the grain strength photographs')
def prepared(camera, guide):
    manual_focus(camera, guide)
    camera.prepare_still_capture()


@walkthrough('Choose every grain strength, including AUTO', start_from=prepared, role='hero',
             hero=ref(menu='film_grain_graininess_item'))
def grain_strength(camera, guide):
    reference = menu.grain_off_reference(camera, guide)
    menu.verify_grain_strengths(camera, guide, *reference)
    auto.verify_auto(camera, guide, *reference)
