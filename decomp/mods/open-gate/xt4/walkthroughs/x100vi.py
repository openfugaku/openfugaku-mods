"""X-T4 2.12: the 3:2 frames of MOVIE MODE, on the page of wheels of the menu look the camera opens in."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import tree_nav as nav
from emulator.viewer.xt4_212.movie_wheels import (
    FHD_3_2, FRAME, RATE, RATE_29_97, RATE_59_94, MovieWheels, enter_movie, quiet)
from tools.walkthroughs.fixtures import card_files

CLEAN_CARD = {'FUJIMOD/SETTINGS.JSN': b'{"menu":{},"open_gate":{"on":false}}'}


@card_files(CLEAN_CARD)
@walkthrough('Choose a 3:2 movie frame on the X-T4', role='test', feature='open_gate')
def frame(camera, guide):
    wheels = MovieWheels(camera)
    with guide.step('Turn the STILL/MOVIE dial to MOVIE'):
        enter_movie(camera)
    assert camera.mod_value('open_gate_on') == 0
    with guide.step('Choose MOVIE MODE'):
        wheels.open()
    with guide.step('Choose FHD 3:2'):
        wheels.choose(FRAME, FHD_3_2)
    assert camera.mod_value('open_gate_on') == 1
    with guide.step('Choose 29.97P; rates that 3:2 cannot record are gray'):
        wheels.choose(RATE, RATE_29_97)
    assert RATE_59_94 in wheels.read(RATE).refused, wheels.read(RATE)
    wheels.apply()
    quiet(camera, 4)
    assert camera.mod_value('open_gate_on') == 1
    nav.close_menu(camera)
    with guide.step('The live view shows the whole 3:2 frame'):
        camera.wait_until(lambda: camera.mod_value('og_chosen_3_2') == 1, 'the 3:2 live view', seconds=10)
        quiet(camera, 10)
    assert camera.mod_value('open_gate_faults') == 0
    assert camera.focal_health().error == 0
