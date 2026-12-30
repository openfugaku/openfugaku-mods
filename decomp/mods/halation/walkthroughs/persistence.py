"""HALATION STRENGTH and COLOR survive native POWER shutdown and a cold boot
with the same SD and NAND media."""

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.framing.outcomes import apply_menu_choice
from tools.walkthroughs import saved_settings

ULTRA, RED = 4, 2


def _section(camera):
    return saved_settings.section(camera, 'halation')


def _choice(camera, guide, item, index, label):
    row = ref(menu=item)
    camera.select_menu_item(row)
    camera.open_menu_item(row)
    with guide.step(f'Read {label} after restarting'):
        assert camera.menu()['selected_item']['value'] == index
    camera.press('menu')


@walkthrough('Keep HALATION after turning the camera off and on')
def power_cycle(camera, guide):
    apply_menu_choice(camera, guide, 'halation_strength_item', ULTRA, 'ULTRA')
    apply_menu_choice(camera, guide, 'halation_color_item', RED, 'RED')
    saved = {'strength': 'ultra', 'color': 'red'}
    camera.wait_until(lambda: _section(camera) == saved, 'HALATION saved', seconds=10)
    camera.return_to_shooting()
    with guide.fixture('Turn POWER off, then cold boot with the same SD and NAND media'):
        camera.power_cycle()
    camera.wait_until(lambda: (camera.word('halation_strength'), camera.word('halation_color')) == (ULTRA, RED),
                      'restore HALATION', seconds=15)
    _choice(camera, guide, 'halation_strength_item', ULTRA, 'ULTRA')
    _choice(camera, guide, 'halation_color_item', RED, 'RED')
    assert _section(camera) == saved
    camera.return_to_shooting()
