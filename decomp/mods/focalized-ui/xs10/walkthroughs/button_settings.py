"""X-S10 3.11: Fujimod's settings on the camera's buttons.

SET UP > BUTTON/DIAL SETTING > FUNCTION (Fn) SETTING offers each of them once, by its own name, after the camera's
functions; the switches of HIDE FEATURES are not among them. MATTE goes on the Q button and HALATION COLOR on REC. In
the shooting screen each button opens the setting's choices under that name, and the value chosen there is the one the
menu shows. The camera keeps such an assignment until it is switched off (lib/menu/xp4/function_assignments.c)."""
from collections import Counter

from emulator.viewer.xs10_311 import focal_nav as nav
from emulator.viewer.xt3_511.focal_nav import clean
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.settings_save import wait_loaded

from . import fn_rows

REC, Q = 1, 3               # row keys of FUNCTION (Fn) SETTING
LAST_STOCK = 'NONE'         # the camera's own list ends with it
SETTINGS = {'MATTE', 'HALATION', 'HALATION COLOR', 'HALATION SIZE', 'DESQUEEZE', 'DESQUEEZE JPEG', 'FRAMING GUIDELINE',
            'RECIPE IN EXIF', 'HUD LAYOUT', 'BUILD OVERLAY', 'ZONE READOUT', 'SHOW IN AF', 'CIRCLE OF CONFUSION', 'UNITS'}
SWITCHES = {'LIGHT LEAKS', 'FILM BORDERS', 'CARD FILMS', 'HIDE FILMS', 'MENU ANIMATIONS', 'ZONE FOCUS'}
RESOURCES = 0x18            # offset of the texts in a menu table's header
DECLARED_TEXT = 0xfe000000  # a text a mod declares: this plus the address of {magic, text} (lib/menu/xp4-text)
LABEL = 0xfe800000          # a label of the engine: this plus its index
LABEL_BYTES = 32            # XPP_MENU_LABEL


def _row(camera, key):
    fn = fn_rows.fn
    nav.goto_index(camera, fn.row_keys(camera, fn_rows._fn(camera)).index(key))
    return nav.focused(camera)[0]


def _choose(camera, guide, row, names, wanted):
    """Take `wanted` in the open list of the button `row`."""
    with guide.step(f'Choose {row} > {wanted}'):
        nav.apply_choice(camera, names.index(wanted))
    nav.wait_row_shows(camera, row, wanted)


def _use(camera, guide, button, name, variable, value):
    """The button opens the choices of `name`; the choice `value` steps below the first is taken."""
    assert nav.mod_int(camera, variable) == 0, (name, nav.mod_int(camera, variable))
    with guide.step(f'Press the button: the choices of {name} open'):
        camera.press(button, until=lambda: camera.menu_open() and _title(camera) == name,
                     description=f'the choices of {name}')
    for step in range(1, value + 1):
        camera.press('down', until=lambda step=step: nav.mod_int(camera, variable) == step, description=f'{name} {step}')
    camera.press('menu_ok', until=lambda: not camera.menu_open(), description='the shooting screen')
    assert nav.mod_int(camera, variable) == value, (name, nav.mod_int(camera, variable))


def _title(camera):
    """The title of the choices that are open, '' while there is none."""
    table = camera.u32(camera.catalog.data['observation']['menu_node'])
    word = camera.u32(camera.u32(table + RESOURCES)) if table else 0
    if word & ~0xfff == LABEL:
        text = camera.mod_address('xpp_menu_labels') + (word & 0xfff) * LABEL_BYTES
    elif word > LABEL:
        text = camera.u32(word - DECLARED_TEXT + 4)
    else:
        return ''
    return camera.read(text, LABEL_BYTES).split(b'\0')[0].decode('ascii')


@walkthrough("Put Fujimod's settings on buttons of the X-S10", role='test')
def settings_on_buttons(camera, guide):
    wait_loaded(camera, seconds=30)
    camera.set_mode_dial('M')
    fn_rows._open(camera, 'BUTTON/DIAL SETTING', 'FUNCTION (Fn) SETTING')
    q = _row(camera, Q)
    nav.open_picker(camera, q)
    names = [clean(name) for name in nav.picker_choices(camera)]
    with guide.step('The list of the Q button has every setting once', ', '.join(names[names.index(LAST_STOCK) + 1:])):
        twice = [name for name, count in Counter(names).items() if count > 1]
        assert SETTINGS <= set(names) and not twice and not SWITCHES & set(names), (
            sorted(SETTINGS - set(names)), twice, sorted(SWITCHES & set(names)))
    _choose(camera, guide, q, names, 'MATTE')
    row = _row(camera, REC)
    nav.open_picker(camera, row)
    _choose(camera, guide, row, names, 'HALATION COLOR')
    fn_rows._close(camera)
    _use(camera, guide, 'movie_recording_button', 'HALATION COLOR', 'halation_color', 2)
    _use(camera, guide, 'quick', 'MATTE', 'FM_Matte_choice', 2)
    nav.open_page(camera)
    nav.goto_row(camera, 'MATTE')
    with guide.step('The menu shows the matte that the button chose', nav.focused(camera)[1]):
        assert nav.focused(camera)[1] == 'WHITE MEDIUM', nav.focused(camera)
    nav.enter_group(camera, 'FILM EFFECTS')
    nav.enter_group(camera, 'HALATION')
    nav.goto_row(camera, 'COLOR')
    with guide.step('The menu shows the color that the button chose', nav.focused(camera)[1]):
        assert nav.focused(camera)[1] == 'RED', nav.focused(camera)
    nav.leave_group(camera)
    nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0
