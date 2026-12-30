"""DIGITAL FOCAL LENGTH as a button action: each press steps 28, 35, 50, 28mm."""
from fujimod.walkthroughs import ref, walkthrough
from decomp.mods.controls.walkthroughs.controls import _choose, _option, _wait
from decomp.mods.controls.walkthroughs.picker import row_value
from decomp.mods.controls.walkthroughs.selection import saved_binding

from ._focal import remember_zoom, CONT_MODE, FOCAL_LENGTHS, applied, card_choice, power_cycle, single_frame, wait_saved, word
from .shooting_menu import read_menu

ACTION = 'digital_focal_length'


def _assignment_direction(camera, key):
    menu = camera.menu()
    keys = [row['value'] for row in menu['raw_items']]
    start, target = keys.index(menu['selected_item']['value']), keys.index(key)
    if menu['wraps_navigation']:
        return 'up' if (start - target) % len(keys) < (target - start) % len(keys) else 'down'
    return 'up' if target < start else 'down'


def assign_fn(camera, guide):
    """BUTTON/DIAL SETTING > FUNCTION (Fn) SETTING > the Wi-Fi function button."""
    camera.return_to_shooting()
    buttons = ref(menu=0x2a)
    wifi = ref(menu=0x2a, key=5)
    with guide.step(t'Choose {buttons.path()}'):
        camera.select_menu_item(buttons)
    camera.open_menu_item(buttons)
    with guide.step(t'Choose {wifi.path(relative_to=buttons)}'):
        camera.select_menu_item(wifi)
    camera.open_menu_item(wifi)
    rows = camera.menu()['raw_items']
    key = camera.assignment_key(ACTION)
    with guide.step('Choose DIGITAL FOCAL LENGTH'):
        camera.until(_assignment_direction(camera, key),
                     lambda menu: menu['selected_item']['value'] == key, len(rows))
    camera.press('menu')
    camera.return_to_shooting()


def _presses(camera):
    return camera.word('focal_length_action_presses')


def _cycle(camera, guide, press, label):
    for step in (1, 2, 0):
        before = _presses(camera)
        with guide.step(f'{label} to choose {FOCAL_LENGTHS[step]}'):
            press()
            camera.wait_until(lambda: _presses(camera) == before + 1 and applied(camera, step),
                              f'apply {FOCAL_LENGTHS[step]}', seconds=5)
        wait_saved(camera, step)


@remember_zoom
@walkthrough('Step DIGITAL FOCAL LENGTH with a function button')
def function_button(camera, guide):
    assign_fn(camera, guide)
    _cycle(camera, guide, lambda: camera.press('fn'), 'Press the Wi-Fi function button')
    before = _presses(camera)
    with guide.step('Press the Wi-Fi function button to choose 35mm'):
        camera.press('fn')
        camera.wait_until(lambda: _presses(camera) == before + 1 and applied(camera, 1), 'apply 35mm', seconds=5)
    wait_saved(camera, 1)
    power_cycle(camera, guide, 1)
    read_menu(camera, guide, 1, 'Read 35mm after restarting')


@remember_zoom
@walkthrough('Step DIGITAL FOCAL LENGTH with the Q button through BUTTON/DIAL SETTING')
def quick_menu_button(camera, guide):
    option = _option('digital_focal_length')
    _choose(camera, guide, 'bindings_row_quick_menu_button', option)

    def verify(camera, guide):
        camera.return_to_shooting()
        with guide.step('Confirm the Q button assignment'):
            _wait(camera, lambda: saved_binding(camera, 'quick_menu_button', 'digital_focal_length'),
                  'Native binding save did not finish')
        _cycle(camera, guide, lambda: camera.tap_control('quick_menu_button'), 'Press Q')
    item = 'bindings_row_quick_menu_button'
    camera.verify_option(item, row_value(camera, item, option), verify)


@remember_zoom
@walkthrough('Keep DIGITAL FOCAL LENGTH when the function button is pressed in burst')
def unavailable(camera, guide):
    from tools.walkthroughs.drive import select_burst_drive
    assign_fn(camera, guide)
    before = _presses(camera)
    with guide.step('Press the Wi-Fi function button to choose 35mm'):
        camera.press('fn')
        camera.wait_until(lambda: _presses(camera) == before + 1 and applied(camera, 1), 'apply 35mm', seconds=5)
    wait_saved(camera, 1)
    select_burst_drive(camera, guide)
    with guide.step('Press the Wi-Fi function button in burst'):
        assert word(camera, CONT_MODE) == 1 and applied(camera, 0)
        camera.press('fn')
        assert _presses(camera) == before + 1
        assert applied(camera, 0) and card_choice(camera) == '35mm'
    single_frame(camera, guide)
    with guide.step('View 35mm again in single-frame shooting'):
        camera.wait_until(lambda: applied(camera, 1), 'restore 35mm', seconds=5)
