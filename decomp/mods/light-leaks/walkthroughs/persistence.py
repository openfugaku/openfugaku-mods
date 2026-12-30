"""LIGHT LEAKS survive native POWER shutdown and a cold boot with the same SD
and NAND media."""

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.framing.outcomes import apply_menu_choice
from tools.walkthroughs import saved_settings

STRONG, RAINBOW, ON = 2, 2, 1


def _section(camera):
    return saved_settings.section(camera, 'light-leaks')


def _choice(camera, guide, item, index, label):
    row = ref(menu=item)
    camera.select_menu_item(row)
    camera.open_menu_item(row)
    with guide.step(f'Read {label} after restarting'):
        assert camera.menu()['selected_item']['value'] == index
    camera.press('menu')


@walkthrough('Keep LIGHT LEAKS after turning the camera off and on')
def power_cycle(camera, guide):
    apply_menu_choice(camera, guide, 'light_leaks_level_item', STRONG, 'STRONG')
    apply_menu_choice(camera, guide, 'light_leaks_color_item', RAINBOW, 'RAINBOW')
    apply_menu_choice(camera, guide, 'light_leaks_expired_item', ON, 'ON')
    saved = {'leaks': 'strong', 'color': 'rainbow', 'expired': 'on'}
    camera.wait_until(lambda: _section(camera) == saved, 'LIGHT LEAKS saved', seconds=10)
    camera.return_to_shooting()
    with guide.fixture('Turn POWER off, then cold boot with the same SD and NAND media'):
        camera.power_cycle()
    camera.wait_until(lambda: tuple(camera.word(camera.symbols['light_leaks_' + n])
                                    for n in ('level', 'color', 'expired')) == (STRONG, RAINBOW, ON),
                      'restore LIGHT LEAKS', seconds=15)
    _choice(camera, guide, 'light_leaks_level_item', STRONG, 'STRONG')
    _choice(camera, guide, 'light_leaks_color_item', RAINBOW, 'RAINBOW')
    _choice(camera, guide, 'light_leaks_expired_item', ON, 'ON')
    assert _section(camera) == saved
    camera.return_to_shooting()
