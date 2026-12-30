"""The release's Recipes flow (tools/walkthroughs/release-heroes.json) on an X-Processor 4 body: a recipe chosen in
I.Q. > RECIPES is the current one and the camera holds its settings, read back from stock's own store. The guide carries
the shared flow's name (../setting.py), whose SELECT AS CURRENT stands on a page these bodies do not have."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.heroes import scenario

from . import apply_readback as shared


@card_files(shared.FILES)
@walkthrough('A chosen recipe is current and applied', role='test', feature='recipes')
def select_current(camera, guide):
    with scenario(guide, 'selected-recipe-is-current-and-applied'):
        shared.apply_readback(camera, guide)
