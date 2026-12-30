"""X-T4 2.12: the 3:2 entries of MOVIE MODE, through the keypad."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files

from emulator.viewer.xt4_212.stock_menu import StockMenu

MOVIE_MODE = 0x06                                   # MOVIE SETTING's first row
FHD_3_2, RATE_29_97 = 11, 3                         # keys of MOVIE MODE's two columns
CLEAN_CARD = {'FUJIMOD/SETTINGS.JSN': b'{"menu":{"style":"stock"},"open_gate":{"on":false}}'}


def quiet(camera, times=2):
    camera.settle(times * camera._execution['page_quiet_instructions'])


@card_files(CLEAN_CARD)
@walkthrough('Choose a 3:2 movie frame', role='test', feature='open_gate')
def frame(camera, guide):
    menu = StockMenu(camera)
    with guide.step('Turn the STILL/MOVIE dial to MOVIE'):
        camera.set_input('still_movie_mode_dial', 'position', position='MOVIE')
        quiet(camera, 10)
    menu.open()
    page = menu.node()
    with guide.step('Choose MOVIE SETTING > MOVIE MODE'):
        menu.highlight_key(MOVIE_MODE, 'MOVIE MODE')
        page = menu.node()
    menu.open_highlighted()
    quiet(camera)
    with guide.step('Choose FHD 3:2'):
        menu.move_to(menu.keys().index(FHD_3_2))
    rates = menu.node()
    menu._press('right', lambda: menu.node() != rates or FHD_3_2 not in menu.keys(), 'RIGHT to the rates')
    quiet(camera)
    with guide.step('Choose 29.97P; rates that 3:2 cannot record are gray'):
        menu.move_to(menu.keys().index(RATE_29_97))
    menu.choose(page)
    quiet(camera, 4)
    assert camera.mod_value('open_gate_on') == 1
    menu.close()
    with guide.step('The live view shows the whole 3:2 frame'):
        camera.wait_until(lambda: camera.mod_value('og_chosen_3_2') == 1, 'the 3:2 live view', seconds=10)
        quiet(camera, 10)
    assert camera.mod_value('open_gate_faults') == 0
