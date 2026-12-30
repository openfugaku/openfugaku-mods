from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.xe5_choices import CaptureChoices, stock_menu


@needs_built('lib-menu-projection/xp5')
@stock_menu
@walkthrough('HALATION on X-E5 1.12', role='test')
def xe5_halation_menu(camera, guide):
    menu = CaptureChoices(camera, guide)
    menu.open('HALATION')
    rows = (
        ('STRENGTH', ('OFF', 'WEAK', 'MEDIUM', 'STRONG', 'ULTRA',
                      'RED LIGHT', 'RED MEDIUM', 'RED STRONG'), 2),
        ('COLOR', ('WARM', 'NEUTRAL', 'RED'), 0),
        ('SIZE', ('REALISTIC', 'MEDIUM', 'LARGE'), 0),
    )
    for row, (name, options, final) in enumerate(rows):
        menu.exercise(row, name, options)
        menu.choose(row, name, options, final)
    menu.saved('halation', {'strength': 'medium'})
    assert camera.take_photo()['path']
