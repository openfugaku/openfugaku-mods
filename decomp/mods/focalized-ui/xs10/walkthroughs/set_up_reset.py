"""X-S10 3.11: SET UP > USER SETTING > RESET > SET-UP RESET puts the mods' own SET UP settings back too.

Stock's SET-UP RESET sets its own SET UP settings to their first values, among them the language (Japanese in this
emulator), and goes on to START, the language list. MENU/OK there returns to the shooting screen. The rows the mods add
to those pages stayed as they were. Eight of them now go back with stock's: EYE SENSOR DELAY, MENU ANIMATIONS,
DATE FOLDERS, FORMAT CARD NAME, RAW CROP FILE, COMMAND CONTROL, REC BUTTON and the ZONE FOCUS page. The rows that set up
Fujimod itself stay: HIDE FILMS, HIDE FEATURES, DEVTOOLS, MENU STYLE and BOOT SETUP. SETTINGS.JSN has the first values
while START is still up, so they are also back when the camera is switched off there.

- `set_up_reset_rows` starts without a SETTINGS.JSN, which gives the first values, chooses another value on every row
  of the eight in the Focal menu, answers the reset with OK, chooses ENGLISH on START, and reads the rows, the camera's
  values and SETTINGS.JSN, then the values once more after the next start.
- `set_up_reset_card` starts with a SETTINGS.JSN in which the eight and the settings that stay have a value of their
  own. CANCEL in the question changes nothing and writes nothing. After OK, with START up, the eight are at their first
  values in the camera and in the file, with one write; every other section of the file is as it was. ENGLISH on START
  writes nothing more, and the next start has the same.
- `set_up_reset_start` starts with the same file and switches the camera off while START is up.

still_reset.py checks that STILL MENU RESET leaves the eight alone.
"""
import json

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs import saved_settings
from tools.walkthroughs.fixtures import card_files

from emulator.viewer.xs10_311 import focal_nav as nav

from ._handoff import TIMER_HZ
from .stock_actions import answer_reset, ask_reset, cancel_reset
from .stock_handoff import leave_stock, stock_shows
from .still_reset import IO_SAVES, _document, _io, _started

LANGUAGE_LIST = 0x106                   # the setting of START's language list
ENGLISH = 1                             # its row key
LANGUAGE_BYTE = 0x01b60504 + 0x1a7      # stock's live settings bank
BINDING_STOCK = 'stock'
QUIET = 1_000_000_000                   # long enough for a write; AUTO POWER OFF comes before 4e9 instructions
START_TICKS = 3 * TIMER_HZ              # three seconds

# SET UP page: {row: (choice taken, the caption at the first start, the mod variable)}
ROWS = {
    'SCREEN SET-UP': {'EYE SENSOR DELAY': ('0.6 SEC', '0.3 SEC', 'FM_EyeSensorDelay_choice'),
                      'MENU ANIMATIONS': ('OFF', 'ON', 'menu_animations_enabled')},
    'BUTTON/DIAL SETTING': {'COMMAND CONTROL': ('HALATION COLOR', 'DEFAULT', None),
                            'REC BUTTON': ('HALATION', 'DEFAULT', None)},
    'SAVE DATA SET-UP': {'DATE FOLDERS': ('ON', 'OFF', 'save_data_date_folders'),
                         'FORMAT CARD NAME': ('OFF', 'ON', 'save_data_date_card_name'),
                         'RAW CROP FILE': ('OFF', 'ON', 'save_data_raw_crop_file')},
    'ZONE FOCUS': {'ZONE READOUT': ('ON', 'OFF', 'zone_enabled'),
                   'SHOW IN AF': ('ON', 'OFF', 'zone_in_af'),
                   'CIRCLE OF CONFUSION': ('STRICT 0.015', 'STANDARD 0.020', 'zone_coc'),
                   'UNITS': ('FEET', 'METERS', 'zone_feet')},
}
VARIABLES = [row[2] for rows in ROWS.values() for row in rows.values() if row[2]]


def _dial(command, button):
    return {'version': 3, 'command_control': {'action': command}, 'fn1_button': {'action': button}}


# SETTINGS.JSN of set_up_reset_card, without the two buttons. Section: (its value, {mod variable: (value with it, first value)}, its owner).
BACK = {
    'eye_sensor_delay': ({'delay': 'off'}, {'FM_EyeSensorDelay_choice': (0, 1)}, 'FM_EyeSensorDelay_settings'),
    'animations': ({'enabled': False}, {'menu_animations_enabled': (0, 1)}, 'animation_settings'),
    'save_data': ({'date_folders': True, 'date_card_name': False, 'raw_crop_file': False},
                  {'save_data_date_folders': (1, 0), 'save_data_date_card_name': (0, 1),
                   'save_data_raw_crop_file': (0, 1)}, 'save_data_settings'),
    'zone_focus': ({'enabled': 'on', 'in_af': 'on', 'coc': 'strict', 'units': 'feet'},
                   {'zone_enabled': (1, 0), 'zone_in_af': (1, 0), 'zone_coc': (1, 0), 'zone_feet': (1, 0)},
                   'zone_settings'),
}
STAY = {
    'films': {'hidden': [5]},                                              # HIDE FILMS > SEPIA, MONOCHROME shown
    'mods': {'hidden': [4189]},                                             # HIDE FEATURES > VIDEO BITRATE
    'dev_tools': {'build_overlay': True},                                   # DEVTOOLS > BUILD OVERLAY
    'menu': {'style': 'x100vi'},                                            # MENU STYLE, kept for a build that has it
    'sd_autostart': {'enabled': False},                                     # BOOT SETUP
    'screen': {'aspect_ratio': {'width': 5, 'height': 4}},                  # two settings of the still menu
    'halation': {'strength': 'weak'},
}
CHOSEN = {'command_control': 'halation_color', 'fn1_button': 'halation_strength'}     # as in fujimod_bindings[]
FIRST = [BINDING_STOCK] * len(CHOSEN)
FILE = {**{name: row[0] for name, row in BACK.items()}, **STAY, 'controls': {'dial': _dial(*CHOSEN.values())}}
OWNERS = [row[2] for row in BACK.values()] + ['fujimod_bindings_settings']


def _values(camera):
    return {name: nav.mod_int(camera, name) for name in VARIABLES}


def _binding(camera, control):
    """The saved name of a control's live binding."""
    binding = camera.word(camera.mod_address('fujimod_bindings') + 4 * control)
    name = camera.word(camera.mod_address('fujimod_binding_names') + 4 * binding)
    return camera.read(name, 32).split(b'\0')[0].decode('ascii')


def _start_up(camera):
    return camera.menu_open() and stock_shows(camera, LANGUAGE_LIST)


def _start(camera, guide):
    """START, the language list, after the reset."""
    camera.wait_until(lambda: _start_up(camera), "START's language list", seconds=10)
    with guide.step('START, the language list'):
        assert camera.read(LANGUAGE_BYTE, 1)[0] != ENGLISH, "stock's own settings did not go back"


def _in_english(camera, guide):
    """ENGLISH in START's language list, and the shooting screen."""
    keys = [row['key'] for row in camera.menu_table(camera._menu_place()[0])]
    wanted = keys.index(ENGLISH)
    while camera.cursor_row() != wanted:
        before = camera.cursor_row()
        camera.press('up' if before > wanted else 'down', until=lambda before=before: camera.cursor_row() != before,
                     description='the next language')
    record = camera.catalog.modes['record']
    with guide.step('Choose ENGLISH'):
        camera.press('menu_ok', until=lambda: not camera.menu_open() and camera.mode() == record and camera._drawn(),
                     description='the shooting screen')
    assert camera.read(LANGUAGE_BYTE, 1)[0] == ENGLISH


def _pages(camera, visit):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'SET UP'))
    for group, rows in ROWS.items():
        nav.enter_group(camera, group)
        visit(group, rows)
        nav.leave_group(camera)
    nav.close_page(camera)


def _shown(camera, guide, text):
    """Every row of the eight as the menu shows it."""
    values = {}

    def read(group, rows):
        with guide.step(f'{group} {text}'):
            values.update(nav.row_values(camera, rows))
    _pages(camera, read)
    return values


@walkthrough("SET-UP RESET puts the mods' SET UP rows back on the X-S10", role='test')
def set_up_reset_rows(camera, guide):
    _started(camera)
    first, first_shown = _values(camera), {row: values[1] for rows in ROWS.values() for row, values in rows.items()}
    assert first == {name: pair[1] for _, values, _ in BACK.values() for name, pair in values.items()}, first
    assert _bindings(camera) == FIRST, _bindings(camera)

    def choose(group, rows):
        for row, (choice, caption, _) in rows.items():
            assert nav.row_values(camera, [row]) == {row: caption}, nav.row_values(camera, [row])
            with guide.step(f'Choose {group} > {row} > {choice}'):
                nav.choose_label(camera, row, choice)
            nav.wait_row_shows(camera, row, choice)
    _pages(camera, choose)
    chosen = _values(camera)
    assert all(chosen[name] != first[name] for name in VARIABLES), (first, chosen)
    assert _bindings(camera) == list(CHOSEN.values()), _bindings(camera)
    _document(camera, lambda document: all(document.get(name) for name in (*BACK, 'controls')))

    answer_reset(camera, guide, 'SET-UP RESET')
    _start(camera, guide)
    _in_english(camera, guide)
    assert _values(camera) == first, _values(camera)
    assert _bindings(camera) == FIRST, _bindings(camera)
    shown = _shown(camera, guide, 'after SET-UP RESET')
    assert shown == first_shown, shown
    _document(camera, lambda document: not document.get('zone_focus'))

    with guide.step('Switch the camera off and start it again'):
        camera.restart_with_sd_card()
    _started(camera)
    assert _values(camera) == first and _bindings(camera) == FIRST, (_values(camera), _bindings(camera))
    assert camera.focal_health().error == 0, camera.focal_health()


def _back(index):
    return {name: pair[index] for _, values, _ in BACK.values() for name, pair in values.items()}


def _bindings(camera):
    return [_binding(camera, control) for control in range(len(CHOSEN))]


def _still_quiet(camera):
    """Time for a write, on the shooting screen."""
    camera._run_for(QUIET)
    assert not camera.menu_open() and camera.mode() == camera.catalog.modes['record'], camera.state()


def _others(document):
    """The document without the eight."""
    rest = {name: value for name, value in document.items() if name not in BACK}
    rest['controls'] = json.loads(json.dumps(rest.get('controls', {})))
    rest['controls'].pop('dial', None)
    return rest


def _with_the_file(camera):
    """The camera has the values of FILE, from its SD card."""
    _started(camera)
    camera.wait_until(lambda: _values(camera) == _back(0) and _bindings(camera) == list(CHOSEN.values()),
                      'the settings of the SD card', seconds=30)
    before = saved_settings.saved(camera)
    assert before == FILE, before


def _saves(camera):
    return [_io(camera, owner, IO_SAVES) for owner in OWNERS]


def _reset_saved(camera, guide):
    """SET-UP RESET with OK. While START is up, one write puts the eight back in SETTINGS.JSN: the document."""
    written = _saves(camera)
    answer_reset(camera, guide, 'SET-UP RESET')
    assert _values(camera) == _back(1), _values(camera)
    assert _bindings(camera) == FIRST, _bindings(camera)
    _start(camera, guide)
    end = camera.board.virtual_ticks + START_TICKS
    while camera.board.virtual_ticks < end:
        camera._run(5_000_000)
    assert _start_up(camera), camera.state()
    assert nav.mod_int(camera, 'x70_settings_power_window') == 0
    assert _saves(camera) == [count + 1 for count in written], (written, _saves(camera))
    document = saved_settings.saved(camera)
    print('SET-UP RESET document', json.dumps(document), flush=True)
    kept = [(name, key) for name, (section, _, _) in BACK.items() for key, value in section.items()
            if document.get(name, {}).get(key) == value]
    assert not kept, (kept, document)
    assert document['controls']['dial'] == _dial(*FIRST), document['controls']
    assert _others(document) == _others(FILE), document
    return document


def _started_again(camera, guide):
    with guide.step('Switch the camera off and start it again'):
        camera.restart_with_sd_card()
    _started(camera)
    camera.wait_until(lambda: _bindings(camera) == FIRST,
                      'the settings of the SD card', seconds=30)
    assert _values(camera) == _back(1), _values(camera)
    assert _others(saved_settings.saved(camera)) == _others(FILE), saved_settings.saved(camera)
    assert camera.focal_health().error == 0, camera.focal_health()


@card_files({saved_settings.SETTINGS: json.dumps(FILE).encode()})
@walkthrough('SET-UP RESET with CANCEL, then OK: the settings that go back and those that stay on the X-S10', role='test')
def set_up_reset_card(camera, guide):
    _with_the_file(camera)
    written = _saves(camera)
    ask_reset(camera, 'SET-UP RESET')
    with guide.step('SET-UP RESET: the question, on CANCEL'):
        pass
    cancel_reset(camera)
    leave_stock(camera)
    _still_quiet(camera)
    assert _values(camera) == _back(0) and _bindings(camera) == list(CHOSEN.values()), _values(camera)
    assert _saves(camera) == written and saved_settings.saved(camera) == FILE

    document = _reset_saved(camera, guide)
    written = _saves(camera)
    _in_english(camera, guide)
    _still_quiet(camera)
    assert _saves(camera) == written and saved_settings.saved(camera) == document, (written, _saves(camera))
    _started_again(camera, guide)


@card_files({saved_settings.SETTINGS: json.dumps(FILE).encode()})
@walkthrough('Switched off on START after SET-UP RESET: the settings stay back on the X-S10', role='test')
def set_up_reset_start(camera, guide):
    _with_the_file(camera)
    _reset_saved(camera, guide)
    _started_again(camera, guide)
