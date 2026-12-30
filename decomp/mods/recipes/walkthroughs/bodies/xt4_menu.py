"""X-T4 2.12: IMAGE QUALITY SETTING > RECIPES in the Focal menu. The X-T4 compiles the same chooser
(recipes/xp4) and Focal page the X-T3 does, so the X-T3 guide's chooser model and steps run here unchanged;
only the guide this body reports is its own."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files

from decomp.mods.recipes.walkthroughs.keypad import menu as shared


@card_files(shared.RECIPES, camera_observes=True)
@walkthrough('Choose and page through RECIPES on the X-T4', role='test')
def recipes_paging(camera, guide):
    shared.recipes_paging(camera, guide)
