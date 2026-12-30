"""FILM BORDERS BORDERS and STYLE survive native POWER shutdown and a cold
boot with the same SD and NAND media."""

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.framing.outcomes import apply_menu_choice
from tools.walkthroughs import saved_settings

ON, SLIDE = 1, 1


def _section(camera):
    return saved_settings.section(camera, 'film-borders')


def _choice(camera, guide, item, index, label):
    row = ref(menu=item)
    camera.select_menu_item(row)
    camera.open_menu_item(row)
    with guide.step(f'Read {label} after restarting'):
        assert camera.menu()['selected_item']['value'] == index
    camera.press('menu')


@walkthrough('Keep FILM BORDERS after turning the camera off and on')
def power_cycle(camera, guide):
    apply_menu_choice(camera, guide, 'borders_enabled_item', ON, 'ON')
    apply_menu_choice(camera, guide, 'borders_style_item', SLIDE, '35MM SLIDE')
    saved = {'borders': 'on', 'style': 'slide'}
    camera.wait_until(lambda: _section(camera) == saved, 'FILM BORDERS saved', seconds=10)
    camera.return_to_shooting()
    with guide.fixture('Turn POWER off, then cold boot with the same SD and NAND media'):
        camera.power_cycle()
    camera.wait_until(lambda: (camera.word('borders_enabled'), camera.word('borders_style')) == (ON, SLIDE),
                      'restore FILM BORDERS', seconds=15)
    _choice(camera, guide, 'borders_enabled_item', ON, 'ON')
    _choice(camera, guide, 'borders_style_item', SLIDE, '35MM SLIDE')
    assert _section(camera) == saved
    camera.return_to_shooting()
