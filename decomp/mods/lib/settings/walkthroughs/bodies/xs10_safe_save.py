"""X-S10 3.11: FUJIMOD/SETTINGS.JSN after POWER off, a power loss and an edit by hand (../../DESIGN.md "Power-safe saves").

../safe_save.py has these cases for cameras whose guides swap SD cards and read the decoded stock menus. Here the rows are
chosen in the Focal menu, and a start is `restart_with_sd_card`: a fresh board with the files the camera's card holds. A
battery pull cannot be emulated, so what one leaves is put on the card between two starts (`_start`).

FILM BORDERS, NEGATIVE and HALATION are the settings checked: each has a section of its own in SETTINGS.JSN. Every save
shares the document, so the sections nobody touched are checked with it."""
import json
from importlib import import_module

from fujimod.emulator import registers
from fujimod.walkthroughs import ref, walkthrough
from tools.emulator.prepare.card import CardFiles
from tools.walkthroughs import saved_settings
from tools.walkthroughs.applicability import needs
from tools.walkthroughs.settings_save import LAST_ERROR, wait_loaded

from decomp.mods.focalized_ui.xs10.walkthroughs import _handoff as handoff
from decomp.mods.focalized_ui.xs10.walkthroughs import ways_out as ways
from decomp.mods.focalized_ui.xs10.walkthroughs.ways_out import POWERING_OFF, without_rest
from decomp.mods.lib.settings.runtime_layout import SALVAGED_OFFSET
from emulator.viewer.xe4_201.walkthrough import fitted_lens
from emulator.viewer.xs10_311 import focal_nav as nav

usb = import_module('decomp.mods.usb-webcam.walkthroughs.focal._usb')
links = import_module('decomp.mods.usb-webcam.walkthroughs.focal.connection')

SETTINGS, TEMP = saved_settings.SETTINGS, 'FUJIMOD/SETTINGS.TMP'
BORDERS, STYLE, NEGATIVE = 'borders_enabled_item', 'borders_style_item', 'negative_item'
NEEDED = ref(menu=BORDERS)
OFF, ON = 0, 1                      # BORDERS, NEGATIVE; HALATION's STRENGTH has OFF first too
FILM, SLIDE, INSTANT = 0, 1, 2      # STYLE; 35MM NEGATIVE is the default
DEFAULTS = OFF, FILM, OFF, OFF

# Stock's reader of the power switch at bit 2 of a status byte, set while the switch is OFF: 0x0122e844 loads the byte,
# and at SWITCH_READ it is in r0. The walkthroughs' X-S10 board wires no contact to it.
SWITCH_READ, SWITCH_OFF = 0x0122e858, 4

# Stock's media task serves every request for the SD card. At REQUEST its message is at r11 - 0x20: the request, and at
# +8 its parameters, whose first word is the callback. UNMOUNT is stock's own at a power-off. DELAY(ms) is stock's sleep.
REQUEST, UNMOUNT, CLOSES, DELAY = 0x00e329c0, 0x136c, (0x137f, 0x1380), 0x012a54c0
SLOW = 250      # ms for each request of the mods, beside the emulated SD card's own time
SD_TASK_UNMOUNTS = 0x012a342c   # sd_monitor_unmount_call: stock's SD card task is ready to unmount


def compact(document):
    return json.dumps(document, separators=(',', ':')).encode()


class _Card:
    """The camera's card for `saved_settings`, which knows this reader's answers for a missing file and a busy card
    (`camera.card_file` raises the board's own error for both)."""

    def __init__(self, camera):
        self.files = CardFiles.for_board(camera.board)

    def card_file(self, path):
        return self.files.read(path)


def _file(camera, name=SETTINGS):
    return saved_settings.read(_Card(camera), name)


def _document(camera):
    return saved_settings.saved(_Card(camera))


def _choices(camera):
    """BORDERS, STYLE, NEGATIVE and HALATION's STRENGTH as the camera uses them."""
    return tuple(nav.mod_int(camera, name) for name in
                 ('borders_enabled', 'borders_style', 'negative_enabled', 'halation_strength'))


def _salvaged(camera):
    """How many damaged files the camera loaded in part since its start."""
    return camera.word(camera.symbols['x70_settings_runtime'] + SALVAGED_OFFSET)


def _start(camera, guide, text, files=()):
    """Switch the camera off and start it again, with `files` put on its card in between. (A guide's own card fixture
    takes only a whole SETTINGS.JSN.)"""
    build = camera.rom_start
    camera.rom_start = lambda catalog, held: build(catalog, {**held, **dict(files)})
    try:
        with guide.step(text):
            camera.restart_with_sd_card()
    finally:
        del camera.rom_start
    wait_loaded(camera, seconds=30)
    for section in ('borders_settings', 'negative_settings', 'halation_settings'):
        assert camera.word(camera.mod_address(section) + LAST_ERROR) == 0, (section, _document(camera))


def _choose(camera, guide, item, index, label, expected):
    """One row in the Focal menu. SETTINGS.JSN is then whole, holds `expected` and nothing else, and is no shorter."""
    size = len(_file(camera) or b'')
    nav.apply_menu_choice(camera, guide, item, index, label)
    camera.wait_until(lambda: _document(camera) == expected, f'SETTINGS.JSN whole with {label}: {expected}', seconds=10)
    assert len(_file(camera)) >= size, (size, _file(camera))


@needs(NEEDED)
@walkthrough('A SETTINGS.JSN cut short keeps its whole sections, and the next save is whole, on the X-S10', role='test')
@without_rest
def cut_short(camera, guide):
    cut = b'{"film-borders":{"borders":"on","style":"slide"},"film-negative":{"negative":"on"},"halation":{"strength":"str'
    _start(camera, guide, 'Switch the camera off, cut SETTINGS.JSN short in the middle of HALATION and start it again',
           {SETTINGS: cut})
    with guide.step('FILM BORDERS and NEGATIVE are as saved, HALATION is at its default'):
        assert _choices(camera) == (ON, SLIDE, ON, OFF), _choices(camera)
        assert _salvaged(camera) >= 1 and _file(camera) == cut, (_salvaged(camera), _file(camera))
    kept = {'film-borders': {'borders': 'on', 'style': 'instant'}, 'film-negative': {'negative': 'on'}}
    _choose(camera, guide, STYLE, INSTANT, 'INSTANT', kept)
    _start(camera, guide, 'Switch the camera off and start it again: the same settings, from a whole file')
    assert _choices(camera) == (ON, INSTANT, ON, OFF) and _salvaged(camera) == 0, (_choices(camera), _salvaged(camera))
    assert _document(camera) == kept, _document(camera)


@needs(NEEDED)
@walkthrough('A save torn by a power loss is not mixed with the one before, and SETTINGS.TMP stays unused, on the X-S10',
             role='test')
@without_rest
def torn_save(camera, guide):
    new = compact({'film-negative': {'negative': 'on'}, 'film-borders': {'borders': 'on', 'style': 'slide'},
                   'halation': {'strength': 'weak'}})
    old = compact({'film-borders': {'borders': 'on', 'style': 'instant'}, 'halation': {'strength': 'strong'}})
    torn = new[:len(new) // 2] + old[len(new) // 2:]        # the new bytes as far as they came, then the old ones
    copy = compact({'film-borders': {'borders': 'on', 'style': 'thin'}}) + b'\n#replace SETTINGS.JSN 00000000 00000000\n'
    _start(camera, guide, 'Switch the camera off, put a SETTINGS.JSN torn in FILM BORDERS and an old SETTINGS.TMP on the '
                          'card, start it again', {SETTINGS: torn, TEMP: copy})
    with guide.step('NEGATIVE, whole in the new bytes, is on; FILM BORDERS and HALATION are at their defaults'):
        assert _choices(camera) == (OFF, FILM, ON, OFF), _choices(camera)
        assert _salvaged(camera) >= 1 and _file(camera) == torn, (_salvaged(camera), _file(camera))
    kept = {'film-borders': {'borders': 'on'}, 'film-negative': {'negative': 'on'}}
    _choose(camera, guide, BORDERS, ON, 'ON', kept)
    _start(camera, guide, 'Switch the camera off and start it again: the same settings, from a whole file')
    assert _choices(camera) == (ON, FILM, ON, OFF) and _salvaged(camera) == 0, (_choices(camera), _salvaged(camera))
    assert _document(camera) == kept, _document(camera)
    with guide.step('SETTINGS.TMP is as it was'):
        assert _file(camera, TEMP) == copy, _file(camera, TEMP)


@needs(NEEDED)
@walkthrough('Settings at their defaults are left out of SETTINGS.JSN and load as defaults, on the X-S10', role='test')
@without_rest
def defaults_left_out(camera, guide):
    assert _choices(camera) == DEFAULTS and not _file(camera), (_choices(camera), _file(camera))
    negative = {'film-negative': {'negative': 'on'}}        # a bystander: it shows that the next start reads the file
    _choose(camera, guide, NEGATIVE, ON, 'ON', negative)
    _choose(camera, guide, BORDERS, ON, 'ON', {'film-borders': {'borders': 'on'}, **negative})
    # The document equals `negative`, so FILM BORDERS has no section, not an empty one either.
    _choose(camera, guide, BORDERS, OFF, 'OFF', negative)
    written = _file(camera)
    _start(camera, guide, 'Switch the camera off and start it again: BORDERS is OFF, NEGATIVE ON')
    assert _choices(camera) == (OFF, FILM, ON, OFF), _choices(camera)
    assert _file(camera) == written and _salvaged(camera) == 0, (_file(camera), written)



def _switch_off(camera, guide, item, index, label, variable, before, after, *, cleaning):
    """MENU/OK on a choice in the Focal menu, and the power switch to OFF as soon as the camera uses the value. Stock then
    switches off: it stays in its shooting mode for the sensor cleaning, 20 s here since the emulated camera never reports
    it as done, then goes to its last mode. Without `cleaning` that wait is over at once."""
    nav.open_page(camera)
    row = nav.reach_item(camera, item)
    nav.open_picker(camera, row)
    nav.move_choice(camera, index)
    assert nav.choice_label(camera) == label, nav.choice_label(camera)
    off = []

    def switch(cpu, core, pc):
        if off:
            cpu.reg_write(registers.R0, cpu.reg_read(registers.R0) | SWITCH_OFF)

    def limit(cpu, core, pc):
        if not cleaning and cpu.reg_read(registers.R2) & ~1 == links.CLEANING_LIMIT_OVER:
            cpu.reg_write(registers.R0, 1)      # ms
    usb.Points(camera).add({SWITCH_READ: switch, links.TIMER_START: limit})
    with guide.step(f'{row}: MENU/OK on {label}, and at once POWER off{"" if cleaning else ", without the sensor cleaning"}'):
        handoff.drive(camera, 'menu_ok', True)
        handoff.until(camera, lambda: nav.mod_int(camera, variable) == index, 2, f'{row} {label} in use')
        off.append(True)
        assert _document(camera) == before, ('saved before the switch', _document(camera))
        handoff.run(camera, .05)
        handoff.drive(camera, 'menu_ok', False)
        took = handoff.until(camera, lambda: camera.mode() == POWERING_OFF, 30, 'the camera to switch off')
        handoff.run(camera, 2)
    print('POWER OFF', row, label, f'last mode after {took:.2f} s, SETTINGS.JSN', _file(camera), flush=True)
    assert _document(camera) == after, ('SETTINGS.JSN after switching off', _file(camera))


@needs(NEEDED)
@walkthrough('POWER off right after a change: SETTINGS.JSN is whole and has it, and so has the next start, on the X-S10',
             role='test')
@without_rest
def power_off_during_save(camera, guide):
    borders = {'film-borders': {'borders': 'on'}}
    _switch_off(camera, guide, BORDERS, ON, 'ON', 'borders_enabled', None, borders, cleaning=True)
    _start(camera, guide, 'Start the camera again: BORDERS is ON')
    assert _choices(camera) == (ON, FILM, OFF, OFF) and _salvaged(camera) == 0, (_choices(camera), _salvaged(camera))
    style = {'film-borders': {'borders': 'on', 'style': 'instant'}}
    _switch_off(camera, guide, STYLE, INSTANT, 'INSTANT', 'borders_style', borders, style, cleaning=False)
    _start(camera, guide, 'Start the camera again: STYLE is INSTANT')
    assert _choices(camera) == (ON, INSTANT, OFF, OFF) and _salvaged(camera) == 0, (_choices(camera), _salvaged(camera))
    assert _file(camera, TEMP) is None, 'a save wrote SETTINGS.TMP'


def _saved_when_off(camera, off, expected):
    """The power switch goes to OFF, and SETTINGS.JSN is whole and holds `expected` once stock has switched off."""
    off.append(True)
    took = handoff.until(camera, lambda: camera.mode() == POWERING_OFF, 30, 'the camera to switch off')
    handoff.run(camera, 2)
    print('POWER OFF', f'last mode after {took:.2f} s, SETTINGS.JSN', _file(camera), flush=True)
    assert _document(camera) == expected, ('SETTINGS.JSN after switching off', _file(camera))


def _power_switch(camera):
    """A list; the switch stands at OFF while it holds something."""
    off = []

    def switch(cpu, core, pc):
        if off:
            cpu.reg_write(registers.R0, cpu.reg_read(registers.R0) | SWITCH_OFF)
    points = usb.Points(camera)
    points.add({SWITCH_READ: switch})
    return off, points


def _date_folders(camera, guide, value):
    """SET UP > SAVE DATA SET-UP > DATE FOLDERS in the camera's own menu, which stays open."""
    with guide.step(f"The camera's own SET UP: DATE FOLDERS to {'ON' if value else 'OFF'}"):
        first = ways.own_menu(camera, ways.SET_UP, ways.CONNECTION)
        ways.key(camera, ways.BACK, lambda: ways.node(camera) != first, 'one list up')
        top = ways.node(camera)
        at, table = next((at, child) for at, (_, child) in enumerate(ways.rows(camera, top)) if child and any(
            ways.name(camera, row) == 'DATE FOLDERS' for _, row, _ in ways.mods_rows(camera, child)))
        assert ways.open_row(camera, top, at, ways.OK, 'SAVE DATA SET-UP') == table
        ways.step_into(camera, ('DATE FOLDERS',), table)
        row = camera.cursor_row()
        ways.key(camera, 'up' if row else 'down', lambda: camera.cursor_row() != row, 'the other value')
        values = ways.node(camera)
        ways.key(camera, ways.OK, lambda: ways.node(camera) != values, 'MENU/OK')
        assert nav.mod_int(camera, 'save_data_date_folders') == value


@fitted_lens
@needs(NEEDED)
@walkthrough("A change in the camera's own SET UP is saved when the camera is switched off with that menu open, on the X-S10",
             role='test')
@without_rest
def set_up_switch_off(camera, guide):
    camera.set_mode_dial('M')
    _date_folders(camera, guide, ON)
    assert _document(camera) is None, ('saved with SET UP open', _document(camera))
    with guide.step('POWER off with SET UP open'):
        _saved_when_off(camera, _power_switch(camera)[0], {'save_data': {'date_folders': True}})
    _start(camera, guide, 'Start the camera again: DATE FOLDERS is ON')
    assert nav.mod_int(camera, 'save_data_date_folders') == ON
    camera.set_mode_dial('M')
    _date_folders(camera, guide, OFF)
    with guide.step('Leave SET UP with DISP/BACK, then POWER off'):
        for _ in range(4):
            if camera.menu_open():
                now = ways.node(camera)
                ways.key(camera, ways.BACK, lambda: ways.node(camera) != now or not camera.menu_open(), 'DISP/BACK')
        assert not camera.menu_open()
        _saved_when_off(camera, _power_switch(camera)[0], {})
    _start(camera, guide, 'Start the camera again: DATE FOLDERS is OFF')
    assert nav.mod_int(camera, 'save_data_date_folders') == OFF


@fitted_lens
@needs(NEEDED)
@walkthrough("PLAY from the camera's own SET UP right after a change: it is saved when the camera is switched off in playback, "
             'on the X-S10', role='test')
@without_rest
def playback_switch_off(camera, guide):
    camera.set_mode_dial('M')
    _date_folders(camera, guide, ON)
    with guide.step('PLAY from SET UP'):
        handoff.tap(camera, 'play')
        handoff.until(camera, lambda: camera.mode() == camera.catalog.modes['play'], 5, 'playback')
        handoff.run(camera, 2)
        assert _document(camera) is None, ('saved in playback', _document(camera))
    with guide.step('POWER off in playback'):
        _saved_when_off(camera, _power_switch(camera)[0], {'save_data': {'date_folders': True}})
    _start(camera, guide, 'Start the camera again: DATE FOLDERS is ON')
    assert nav.mod_int(camera, 'save_data_date_folders') == ON


@needs(NEEDED)
@walkthrough("Stock's unmount at a power-off waits for a save on a slow SD card, on the X-S10", role='test')
@without_rest
def slow_card_power_off(camera, guide):
    """Every request of the save takes 0.25 s more, so stock is ready to unmount after the save's second seek and before its
    close. An unmount there leaves the new text at the old length."""
    _start(camera, guide, 'Start the camera with a SETTINGS.JSN of two sections', {SETTINGS: compact(
        {'film-borders': {'borders': 'on'}, 'film-negative': {'negative': 'on'}})})
    nav.open_page(camera)
    nav.open_picker(camera, nav.reach_item(camera, STYLE))
    nav.move_choice(camera, INSTANT)
    off, points = _power_switch(camera)
    slept, taken, ready = [], [], []
    mods = [range(int(region['address'], 0), int(region['address'], 0) + region['size'])
            for region in camera.inventory.manifest['regions']]

    def request(cpu, core, pc):
        message = cpu.reg_read(registers.R11) - 0x20
        number, parameters = camera.word(message) & 0xffff, camera.word(message + 8)
        callback = camera.word(parameters)
        if number != UNMOUNT and not any(callback in region for region in mods):
            return
        if off and number != UNMOUNT and not slept:
            slept.append(True)
            cpu.reg_write(registers.R0, SLOW)
            cpu.reg_write(registers.LR, REQUEST)
            cpu.reg_write(registers.PC, DELAY)
            return
        slept.clear()
        taken.append((number, camera.board.virtual_ticks))

    def limit(cpu, core, pc):
        if cpu.reg_read(registers.R2) & ~1 == links.CLEANING_LIMIT_OVER:
            cpu.reg_write(registers.R0, 1)      # ms: no wait for the sensor cleaning
    points.add({REQUEST: request, links.TIMER_START: limit,
                SD_TASK_UNMOUNTS: lambda *_: ready.append(camera.board.virtual_ticks)})
    with guide.step('STYLE: MENU/OK on INSTANT, and at once POWER off with a slow SD card'):
        handoff.drive(camera, 'menu_ok', True)
        handoff.until(camera, lambda: nav.mod_int(camera, 'borders_style') == INSTANT, 2, 'STYLE INSTANT in use')
        start = camera.board.virtual_ticks
        off.append(True)
        handoff.run(camera, .05)
        handoff.drive(camera, 'menu_ok', False)
        handoff.until(camera, lambda: any(number == UNMOUNT for number, _ in taken), 30, "stock's unmount")
        handoff.run(camera, 2)
    numbers = [number for number, _ in taken]
    assert ready and set(numbers) > {UNMOUNT}, ('no request of the save seen', ready, numbers)
    print('SLOW CARD', [(hex(number), round((at - start) / 54e6, 3)) for number, at in taken],
          'ready to unmount', round((ready[0] - start) / 54e6, 3), _file(camera), flush=True)
    assert _document(camera) == {'film-borders': {'borders': 'on', 'style': 'instant'}, 'film-negative': {'negative': 'on'}}, \
        ('SETTINGS.JSN after the unmount', _file(camera))
    closed = next((at for number, at in taken[:numbers.index(UNMOUNT)] if number in CLOSES), None)
    assert closed and ready[0] < closed, ('the unmount did not wait for the close', numbers)
    _start(camera, guide, 'Start the camera again: STYLE is INSTANT, NEGATIVE is still ON')
    assert _choices(camera) == (ON, INSTANT, ON, OFF) and _salvaged(camera) == 0, (_choices(camera), _salvaged(camera))
