"""The release's Recipes flow on an X-Processor 4 body: saving the camera's settings as a new recipe needs recipes' page
of settings (EDIT/SAVE CUSTOM SETTING), which these bodies do not link. RECIPES is a chooser there."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_linked


@needs_linked('recipes_setting_page')
@walkthrough('Save Current as New into the library', role='test', feature='recipes')
def save_current_as_new(camera, guide):
    raise AssertionError('A build with the page of settings runs the shared guide (../root.py)')
