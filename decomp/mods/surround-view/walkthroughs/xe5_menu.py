from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.xe5_choices import CaptureChoices, stock_menu


@needs_built('lib-menu-projection/xp5')
@stock_menu
@walkthrough('OUTSIDE FRAME DISPLAY in the FUJIMOD menu', role='test')
def xe5_surround(camera, guide):
    menu = CaptureChoices(camera, guide)
    menu.open('MOD SETTINGS')
    first = menu.first_row('surround-view')
    menu.exercise(first, 'ASPECT PREVIEW', ('OFF', '17:6', '65:24', '2.39:1', '2.35:1', '1.85:1', '16:9', '3:2', '4:3', '5:4', '7:6', '1:1', 'CUSTOM', 'AUTO'))
    menu.exercise(first + 1, 'ZOOM PREVIEW', ('1.00x', '1.25x', '1.40x', '1.60x', '2.00x', 'AUTO'))
    menu.exercise(first + 2, 'OUTSIDE FRAME DISPLAY', ('BLACK', 'DIM', 'LINE'))
    menu.saved('preview_aspect', {'value': 'auto'})
    menu.saved('preview_zoom', {'value': 5})
    menu.saved('preview_surround', {'value': 2})
