from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.xe5_choices import CaptureChoices, stock_menu


@needs_built('lib-menu-projection/xp5')
@stock_menu
@walkthrough('TONE on X-E5 1.12', role='test')
def xe5_tone(camera, guide):
    menu = CaptureChoices(camera, guide)
    menu.open('TONE')
    menu.exercise(0, 'VIGNETTE', ('OFF', 'WEAK', 'MEDIUM', 'STRONG'))
    menu.exercise(1, 'HIGHLIGHT ROLLOFF', ('OFF', 'WEAK', 'STRONG'))
    menu.exercise(2, 'SPLIT TONING', (
        'OFF', 'TEAL/ORANGE WEAK', 'TEAL/ORANGE STRONG', 'BLUE/YELLOW WEAK',
        'BLUE/YELLOW STRONG', 'GREEN/MAGENTA', 'PURPLE/ORANGE',
        'PARTY FLASH WEAK', 'PARTY FLASH STRONG'))
    menu.exercise(3, 'LUT', ('OFF', 'LUT 1', 'LUT 2', 'LUT 3', 'LUT 4', 'LUT 5', 'LUT 6', 'LUT 7'))
    menu.saved('lut', {'value': 7})
    menu.saved('split_toning', {'value': 8})
    assert camera.take_photo()['path']
