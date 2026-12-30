"""Every tone extension survives turning the camera off and on, and reaches
processing again afterwards."""
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import select_choice

from ._values import diagnostics, expected_latch, latched, selected

tone_curve = ref(menu='tone_curve_item')
COLOR = ref(menu='ui_shooting_menu_node', key=3)
COLOR_MINUS_THREE_ROW = 7          # +4 +3 +2 +1 0 -1 -2 -3 -4
WANTED = (1.5, -.5, -3)


def set_tones(camera, guide):
    camera.select_menu_item(tone_curve)
    camera.press('right', navigation=True)
    camera.wait_until(lambda: camera.word(camera.symbols['tone_curve']), 'TONE CURVE open')
    for _ in range(3):
        camera.press('up')
    camera.press('right', navigation=True)
    camera.press('down')
    with guide.step('HIGHLIGHTS +1.5, SHADOWS -0.5'):
        assert (selected(camera, 0), selected(camera, 1)) == WANTED[:2]
    camera.press('menu')
    camera.wait_until(camera.menu_is_open, 'SHOOTING MENU after MENU/OK')
    camera.select_menu_item(COLOR)
    camera.open_menu_item(COLOR)
    key = camera.menu()['raw_items'][COLOR_MINUS_THREE_ROW]['value']
    with guide.step('COLOR -3'):
        select_choice(camera, key)
    camera.press('menu')
    camera.return_to_shooting()


@still_capture_inputs
@walkthrough('Keep the tone extensions after turning the camera off and on')
def power_cycle(camera, guide):
    camera.set_focus_mode('mf')
    set_tones(camera, guide)
    with guide.step('The extensions are in effect'):
        assert tuple(selected(camera, axis) for axis in range(3)) == WANTED
    def saved():
        from tools.emulator.prepare.card import CardBusy, CardChanged, InvalidFile
        try:
            text = camera.card_file('FUJIMOD/SETTINGS.JSN').decode()
        except (CardBusy, CardChanged, InvalidFile):
            return False  # the camera is still writing it
        return all(name in text for name in ('highlight', 'shadow', 'color'))
    camera.wait_until(saved, 'tone extensions saved', seconds=10)
    with guide.fixture('Turn POWER off, then cold boot with the same SD and NAND media'):
        camera.power_cycle()
    camera.wait_until(lambda: tuple(selected(camera, axis) for axis in range(3)) == WANTED,
                      'restore the tone extensions', seconds=15)
    camera.set_focus_mode('mf')
    camera.prepare_still_capture()
    camera.take_photo()
    with guide.step('The next photograph is processed with them'):
        assert latched(camera) == expected_latch(*WANTED), diagnostics(camera)
