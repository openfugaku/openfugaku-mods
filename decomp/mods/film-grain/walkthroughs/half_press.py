"""A shutter half-press on the GRAIN EFFECT page returns to the shooting display.

The page is a lib/menu card opened from the SHOOTING MENU. Before the fix in
lib/menu (cards.c, x70_menu_cards_closed_scene) the camera left the card on
screen and then drew stock SOUND SET-UP over live view."""
from fujimod.walkthroughs import ref, walkthrough
from emulator.viewer.shutter import TICKS_PER_SECOND

GRAIN_EFFECT = ref(menu='film_grain_effect_item')
SETTLE_SECONDS = 1.0


def _assert_shooting(camera, when):
    record = camera.catalog.modes['record']
    mode = camera.session.sample(False)['ui']['mode']
    page = camera.render_probe()['current_page']
    assert not camera.menu_is_open(), f'a menu is open {when} the half-press'
    assert mode == record, f'UI mode {mode} {when} the half-press; expected REC {record}'
    assert camera.shooting_display(), f'scene {page:#x} is displayed {when} the half-press'


@walkthrough('Half-press the shutter on the GRAIN EFFECT page', role='test')
def grain_effect_page(camera, guide):
    with guide.step(t'Choose {GRAIN_EFFECT.path()}'):
        camera.select_menu_item(GRAIN_EFFECT)
    camera.open_menu_item(GRAIN_EFFECT)
    with guide.step('Half-press the shutter'):
        camera.half_press_shutter()
    _assert_shooting(camera, 'right after')
    until = camera.board.virtual_ticks + int(SETTLE_SECONDS * TICKS_PER_SECOND)
    with guide.step(f'{SETTLE_SECONDS:g} s later'):
        camera.wait_until(lambda: camera.board.virtual_ticks >= until, 'settle after the half-press',
                          seconds=SETTLE_SECONDS + 1, until_tick=until)
    _assert_shooting(camera, f'{SETTLE_SECONDS:g} s after')
