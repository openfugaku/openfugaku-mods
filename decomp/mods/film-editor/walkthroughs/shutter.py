"""Native shutter half-press safety on all seven Film Editor canvas screens."""
from emulator.viewer.shutter import TICKS_PER_SECOND
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.films.observe import canvas_screen, editor

from .editor import _open_panel, film_home, film_list, fine_controls


SETTLE_SECONDS = 1.0


def _half_press(camera, guide, screen):
    with guide.step(f'Film Editor screen {screen}'):
        assert canvas_screen(camera) == screen
        state = editor(camera)
        assert state['mode'] == screen - 1
        if screen == 7:
            assert state['dirty'] == 1
    # The editor's live-view host keeps stock on its menu scene. Stock returns a
    # released half-press to the scene it left: a REC page on the X70, the held
    # scene on the X-E2. Either way stock is in REC with no menu.
    held_scene = camera.render_probe()['current_page']
    with guide.step('Half-press the shutter'):
        camera.half_press_shutter()
    record = camera.catalog.modes['record']
    for when in ('right after', f'{SETTLE_SECONDS:g} s after'):
        if when != 'right after':
            until = camera.board.virtual_ticks + int(SETTLE_SECONDS*TICKS_PER_SECOND)
            camera.wait_until(lambda: camera.board.virtual_ticks >= until, 'settle after the half-press',
                              seconds=SETTLE_SECONDS + 1, until_tick=until)
        mode = camera.session.sample(False)['ui']['mode']
        opened = camera.menu()['menu_id'] if camera.menu_is_open() else None
        assert opened is None, (
            f'Film Editor screen {screen}: menu {opened:#x} open {when} a shutter half-press')
        assert mode == record, (
            f'Film Editor screen {screen}: UI mode {mode} {when} a shutter half-press; expected REC {record}')
        scene = camera.render_probe()['current_page']
        assert camera.shooting_display() or scene == held_scene, (
            f'Film Editor screen {screen}: scene {scene:#x} displayed {when} a shutter half-press, from {held_scene:#x}')


@walkthrough('Half-press the shutter in the Film Editor list', role='test', start_from=film_list)
def half_press_list(camera, guide):
    _half_press(camera, guide, 1)


@walkthrough('Half-press the shutter in the Film Editor home', role='test', start_from=film_home)
def half_press_home(camera, guide):
    _half_press(camera, guide, 2)


@walkthrough('Half-press the shutter in the film tone curve', role='test', start_from=film_home)
def half_press_tone_curve(camera, guide):
    _open_panel(camera, guide, 0, 'TONE CURVE')
    _half_press(camera, guide, 3)


@walkthrough('Half-press the shutter in the film color matrix', role='test', start_from=film_home)
def half_press_color_matrix(camera, guide):
    _open_panel(camera, guide, 1, 'COLOUR')
    _half_press(camera, guide, 4)


@walkthrough('Half-press the shutter in film saturation and hue', role='test', start_from=film_home)
def half_press_saturation_hue(camera, guide):
    _open_panel(camera, guide, 2, 'SATURATION / HUE')
    _half_press(camera, guide, 5)


@walkthrough('Half-press the shutter in film brightness bands', role='test', start_from=film_home)
def half_press_brightness_bands(camera, guide):
    _open_panel(camera, guide, 3, 'SATURATION BY BRIGHTNESS')
    _half_press(camera, guide, 6)


@walkthrough('Half-press the shutter in the film save popup', role='test', start_from=fine_controls)
def half_press_save_popup(camera, guide):
    _half_press(camera, guide, 7)
