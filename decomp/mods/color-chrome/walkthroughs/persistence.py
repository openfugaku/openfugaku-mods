"""COLOR CHROME EFFECT and FX BLUE survive native POWER shutdown and a cold
boot with the same SD and NAND media."""

from decomp.mods.lib.settings.runtime_layout import COUNT_OFFSET, MAX_FILES
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.framing.outcomes import apply_menu_choice
from tools.walkthroughs import saved_settings

WEAK, STRONG = 1, 2


def _section(camera):
    return saved_settings.section(camera, 'color-chrome')


def _choice(camera, guide, item, index, label):
    row = ref(menu=item)
    camera.select_menu_item(row)
    camera.open_menu_item(row)
    with guide.step(f'Read {label} after restarting'):
        assert camera.menu()['selected_item']['value'] == index
    camera.press('menu')


@walkthrough('Keep COLOR CHROME after turning the camera off and on')
def power_cycle(camera, guide):
    owners = camera.word(camera.symbols['x70_settings_runtime'] + COUNT_OFFSET)
    guide.report['settings_owners'] = owners
    assert 0 < owners <= MAX_FILES, owners
    apply_menu_choice(camera, guide, 'color_chrome_effect_item', STRONG, 'STRONG')
    apply_menu_choice(camera, guide, 'color_chrome_blue_item', WEAK, 'WEAK')
    saved = {'effect': 'strong', 'blue': 'weak'}
    camera.wait_until(lambda: _section(camera) == saved, 'COLOR CHROME saved', seconds=10)
    camera.return_to_shooting()
    with guide.fixture('Turn POWER off, then cold boot with the same SD and NAND media'):
        camera.power_cycle()
    camera.wait_until(lambda: (camera.word('color_chrome_effect'), camera.word('color_chrome_blue')) == (STRONG, WEAK),
                      'restore COLOR CHROME', seconds=15)
    _choice(camera, guide, 'color_chrome_effect_item', STRONG, 'STRONG')
    _choice(camera, guide, 'color_chrome_blue_item', WEAK, 'WEAK')
    assert _section(camera) == saved
    camera.return_to_shooting()
