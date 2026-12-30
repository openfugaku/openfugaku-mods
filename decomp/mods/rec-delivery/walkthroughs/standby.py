"""The QR scanner and Wi-Fi take turns with stock's C heap (lib/wifi).

Stock's Wi-Fi driver crashes the camera when it stops after a start that did
not get all its buffers, which is what the scanner's memory left it with.
"""

from decomp.mods.recipe_qr_import.walkthroughs.read import detect_when, prepare, review_open, set_scene, wait_review
from decomp.mods.rec_delivery.walkthroughs.pair import PREVIOUS, RECEIVER, show_code
from decomp.mods.recipes.walkthroughs._fixtures import WRITABLE_CARD
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import card_files, still_capture_inputs

CONNECT = ref(menu='companion_setup__rec_connect_item')
DRIVER, BORROWER = 0, 4


def held(camera, side):
    return camera.word(camera.symbols['FM_WifiHeap_state'] + side) != 0


def one_owner(camera):
    assert not (held(camera, DRIVER) and held(camera, BORROWER)), 'Wi-Fi and the scanner share the heap'


def wait_for(camera, side, on, what, seconds):
    def reached():
        # The driver announces itself first and starts only when it is alone.
        return held(camera, side) == on and not (held(camera, DRIVER) and held(camera, BORROWER))

    camera.wait_until(reached, what, seconds=seconds, track_frames=False)


def read_code(camera):
    """Having the memory is not enough: the scanner must still read a code."""
    wait_for(camera, BORROWER, True, 'the scanner has the memory', 60)
    show_code(camera)
    wait_review(camera, expected=('PAIR WITH COMPANION?',))
    camera.press('menu', capture=False)
    camera.wait_until(lambda: not review_open(camera), 'cancel pairing')
    set_scene(camera)
    camera.advance(230_000_000)


@card_files({**WRITABLE_CARD, RECEIVER: PREVIOUS})
@still_capture_inputs
@walkthrough('Scan a code with a paired phone out of range', role='test')
def out_of_range(camera, guide):
    with guide.step('Leave the camera in REC until it looks for the phone'):
        wait_for(camera, DRIVER, True, 'Wi-Fi starts by itself', 60)
    prepare(camera, guide)
    detect_when(camera, guide, 2, 'CONTINUOUS')
    with guide.step('Scan a code once the camera stops looking'):
        wait_for(camera, BORROWER, True, 'the scanner has the memory', 60)
        assert not held(camera, DRIVER)
        read_code(camera)
    with guide.step('Keep Wi-Fi off while the scanner is selected'):
        for _ in range(20):
            camera.advance(96_000_000)
            one_owner(camera)
            assert held(camera, BORROWER)


@card_files({**WRITABLE_CARD, RECEIVER: PREVIOUS})
@still_capture_inputs
@walkthrough('Connect to the phone with QR CODE SCANNER selected', role='test')
def connect(camera, guide):
    prepare(camera, guide)
    detect_when(camera, guide, 2, 'CONTINUOUS')
    read_code(camera)
    with guide.step('Choose CONNECT NOW'):
        camera.select_menu_item(CONNECT)
        camera.press('menu', capture=False)
        wait_for(camera, DRIVER, True, 'Wi-Fi starts after the scanner lets go', 15)
        assert not held(camera, BORROWER)
    with guide.step('Keep the menu open until the phone is not found'):
        camera.wait_until(lambda: not held(camera, DRIVER), 'Wi-Fi stops after a failed join',
                          seconds=60, track_frames=False)
        page = camera.focalized_ui_menu.snapshot(camera.board)
        assert page and page.title.utf8 == b'COMPANION APP SETUP'
    with guide.step('Return to the scanner'):
        camera.return_to_shooting()
        read_code(camera)
