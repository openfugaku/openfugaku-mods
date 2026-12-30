"""Every HIGH ISO NR option in the default FUJIMOD menu."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.fixtures import still_capture_inputs
from . import shooting_menu as menu


@still_capture_inputs
@needs_built('focalized-ui')
@walkthrough('Choose every HIGH ISO NR setting', role='hero', hero=menu.NOISE_REDUCTION)
def noise_reduction(camera, guide):
    menu.run_fujimod_hero(camera, guide)
