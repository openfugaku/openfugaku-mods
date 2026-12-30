from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.xe5_choices import CaptureChoices, stock_menu


@needs_built('lib-menu-projection/xp5')
@stock_menu
@walkthrough('FRAMING GUIDELINE in the FUJIMOD menu', role='test')
def xe5_framing_guide(camera, guide):
    menu = CaptureChoices(camera, guide)
    menu.open('MOD SETTINGS')
    menu.exercise(menu.first_row('framing-guideline'), 'FRAMING GUIDELINE', (
        'OFF', 'GOLDEN RATIO', 'GOLDEN SPIRAL BOTTOM LEFT', 'GOLDEN SPIRAL BOTTOM RIGHT',
        'GOLDEN SPIRAL TOP LEFT', 'GOLDEN SPIRAL TOP RIGHT', 'DYNAMIC SYMMETRY'))
    menu.saved('framing_guide', {'value': 6})
