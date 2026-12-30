"""X-S10 3.11: the Focal page at the mode dial's movie position lists the stock movie menu's tabs.

The X-S10's movie position has a menu of its own (MOVIEMENU_TAB_TBL, first tab key 0x66), as stock's MENU shows
it there: MOVIE SETTING, IMAGE QUALITY SETTING (MOVIEMENU_IMAGE_TBL, whose FILM SIMULATION is the movie's own
setting), AF/MF SETTING, AUDIO SETTING, TIME CODE SETTING and SET UP. The target names that first tab key and the
movie record mode (`FOCALIZED_XT3_MOVIE_FIRST_TAB_KEY`, `FOCAL_XT3_RECORD_MODE_MOVIE`), and while the record mode is
the movie one the page reads its tabs from that tab table. The movie SET UP tab is another header over the stock SET
UP rows, so it shows the same groups as the REC SET UP, FujiMod's included. Back at a still position the page lists
the REC menu's tabs again. The movie position starts the movie live view and its sound DMA, so the guide selects the
movie recording inputs.

A row stock runs is handed to stock's own menu by its keys (focalized-ui/xt3_stock_handoff.c), along the tables
stock shows: at the movie position MENU opens the movie tab table and the movie SET UP header, not the REC ones the
movie SET UP tab's rows are read from. SET UP > CONNECTION SETTING > CONNECTION MODE (setting 0x1a8, one of
FOCAL_XT3_MENU_STOCK_LISTS) opens stock's list there as at a still position. A route along the REC tables never
matched stock's open table: the walk sent MENU/OK and DISP/BACK in turn up to its key limit (48 keys, 11.6 s under
the loading ring in this emulator) and ended on the shooting screen with no list.

AF/MF SETTING > AF-C CUSTOM SETTING holds two scales stock draws as sliders, TRACKING SENSITIVITY (0 quick to 4
locked on) and AF SPEED (-5 slow to +5 fast). Their value records caption no value; word 1, the row value, is the
number stock's page row draws ("+4" to "0" for keys 0 to 4, "+5" to "-5" for keys 0 to 10). Stock stores
TRACKING SENSITIVITY as the number (key 1 is 3) and AF SPEED as the key (key 6 is -1): a stock boot of this
emulator, every position of both sliders, 2026-12-23. The Focal lists labelled each position with its key, so
TRACKING SENSITIVITY's 3 stored 1 and AF SPEED's 6 stored stock's -1; `afc_scales` checks the labels against the
bytes stored. Stock's sliders describe the scale in two lines each (SETS THE TRACKING / SENSITIVITY ON THE SUBJECT;
ADJUST AF SPEED FROM 11 LEVELS / TO OBTAIN SUITABLE EFFECT FOR THE MOVIE, the same boot day). Each is a message of
two lines; the Focal list read a third, which stock's resolver answers with the first line of the message stored
after it (the other scale's), and its panel cut the second AF SPEED line at the screen's edge, losing MOVIE. The
model now stops at the message's own count of lines (uilib_text_lines) and the panel condenses a line to fit;
`afc_scale_descriptions` counts the letters drawn on each line of the panel.

TIME CODE SETTING > START TIME SETTING (setting 0x418) lists MANUAL INPUT, CURRENT TIME and RESET: commands, not
values. On a stock boot of this emulator (2026-12-23) MENU/OK on CURRENT TIME set the time code from the clock at
once (+0xd0 0 to 98, +0xd1 0 to 2, +0x2e1 0 to 59) and left the list open; MENU/OK on RESET asked START TIME RESET
OK? with the cursor on CANCEL, and UP then MENU/OK put the three bytes back to 0. As a Focal page of three rows
MENU/OK on CURRENT TIME and on RESET did nothing, so the list is one of FOCAL_XT3_MENU_STOCK_LISTS and `start_time`
presses both commands in stock's own list.

IMAGE QUALITY SETTING > TONE CURVE is the movie menu's own pair of settings, HIGHLIGHTS 0x472 (+0x305) and SHADOWS
0x474 (+0x307), stored as 4 for 0 and one more for each half step up. Stock (same boot day): the row reads
"H 0  S 0"; its screen opens on HIGHLIGHTS; UP stores the next higher value at once (4 to 5), DOWN the next lower,
RIGHT goes to SHADOWS; DISP/BACK puts both back, MENU/OK keeps both. The Focal page showed no value and opened two
bare numbers whose DOWN raised the value; it now opens the tone curve editor the still row opens, on the movie pair
(XPP_SETP_HIGHLIGHT_MOVIE, XPP_SETP_SHADOW_MOVIE), and `tone_curve` presses stock's keys in it.

IMAGE QUALITY SETTING > MOUNT ADAPTOR SETTING (one setting, the row of the movie and of the still menu) reads the
focal length of the lens in use on stock's row: 21mm with LENS 1 and, once DOWN in stock's list made LENS 2 the
lens in use (+0x395 0 to 1; DISP/BACK there is SET), 24mm (same boot day). The focal lengths are sixteen-bit
millimetres in the bank, +0x100 for LENS 1 and two bytes a lens (21, 24, 28, 35, 50, 75 as found), where stock's
stored-settings getter reads them. The Focal row showed no value; `mount_adaptor` reads it with both lenses, at the
movie and at a still position."""
import struct

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import movie_recording_inputs

from emulator.viewer.xs10_311 import focal_nav as nav

from . import _handoff as handoff

MOVIE_TABS = ['MOVIE SETTING', 'IMAGE QUALITY SETTING', 'AF/MF SETTING', 'AUDIO SETTING', 'TIME CODE SETTING',
              'SET UP']
# The first REC tabs at M (the still menu): its IMAGE QUALITY SETTING opens the REC menu, and SHOOTING SETTING is
# no movie tab.
REC_TABS = ['IMAGE QUALITY SETTING', 'AF/MF SETTING', 'SHOOTING SETTING']
UI_SETP_CONNECTION_MODE = 0x1a8          # the setting of stock's CONNECTION MODE list
CONNECTION_MODE = 0x01b60504 + 0x1c5    # its byte in stock's live settings bank


@movie_recording_inputs
@walkthrough('The Focal page lists the movie menu at the movie position on the X-S10', role='test')
def movie_tabs(camera, guide):
    camera.set_mode_dial('F')
    nav.open_page(camera)
    titles = nav.tab_titles(camera)
    assert titles == MOVIE_TABS, titles
    nav.rail_to(camera, nav.tab_index(camera, 'IMAGE QUALITY SETTING'))
    with guide.step('At F: the movie IMAGE QUALITY SETTING tab'):
        rows = nav.row_labels(camera)
    assert rows[0] == 'FILM SIMULATION' and 'INTERFRAME NR' in rows, rows
    nav.rail_to(camera, nav.tab_index(camera, 'SET UP'))
    with guide.step('At F: SET UP'):
        rows = nav.row_labels(camera)
    assert rows[0] == 'USER SETTING' and 'FUJIMOD SET-UP' in rows, rows
    nav.close_page(camera)
    camera.set_mode_dial('M')
    nav.open_page(camera)
    titles = nav.tab_titles(camera)
    with guide.step('At M: the REC menu'):
        pass
    assert titles[:len(REC_TABS)] == REC_TABS and 'TIME CODE SETTING' not in titles, titles
    nav.close_page(camera)
    assert camera.focal_health().error == 0


def _stock_setting(camera):
    """The setting of stock's open menu table (header: u16 index, u8 kind, u8 flags, u16 property), or None."""
    table = camera.u32(camera.catalog.data['observation']['menu_node'])
    return struct.unpack('<H', camera.read(table + 4, 2))[0] if table else None


@movie_recording_inputs
@walkthrough("Open stock's CONNECTION MODE list from the Focal menu at the movie position on the X-S10", role='test')
def connection_mode(camera, guide):
    camera.set_mode_dial('F')
    nav.open_page(camera)
    assert nav.tab_titles(camera) == MOVIE_TABS, nav.tab_titles(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'SET UP'))
    nav.enter_group(camera, 'CONNECTION SETTING')
    nav.goto_row(camera, 'CONNECTION MODE')
    held = camera.read(CONNECTION_MODE, 1)[0]
    stock_list = lambda: (not nav.page_open(camera) and camera.menu_open()
                          and _stock_setting(camera) == UI_SETP_CONNECTION_MODE)
    handoff.press_ok(camera, stock_list, "stock's CONNECTION MODE list")
    with guide.step("At F: MENU/OK on CONNECTION MODE opens stock's list"):
        pass
    assert camera.focal_health().error == 0, camera.focal_health()
    # Stock's own keys from here: DISP/BACK leaves the list, and the Focal page is back.
    handoff.leave_stock(camera)
    assert camera.read(CONNECTION_MODE, 1)[0] == held, (held, camera.read(CONNECTION_MODE, 1)[0])
    assert camera.focal_health().error == 0


BANK, BANK_BYTES = 0x01b60504, 0x95f8    # stock's live settings bank
# Bytes of the bank that move with no key pressed (seen in stock boots of this emulator): not settings.
BANK_NOISE = frozenset((0x1c, 0x3c, 0x40, 0xac, 0xbc, 0xc0, 0x7a7c, 0x7a7d, 0x7a7f))
# Each scale: its byte in the bank, and (the text stock's page row draws, the byte stock stores) for each
# position in the order of stock's value table, which the Focal list keeps.
AFC_SCALES = {
    'TRACKING SENSITIVITY': (0x434, [('+4', 4), ('+3', 3), ('+2', 2), ('+1', 1), ('0', 0)]),
    'AF SPEED': (0x441, [('+5', 0), ('+4', 1), ('+3', 2), ('+2', 3), ('+1', 4), ('0', 5),
                         ('-1', 6), ('-2', 7), ('-3', 8), ('-4', 9), ('-5', 10)]),
}
INFO_SLOTS = 5                            # the rows the describing picker shows (stock_info_picker)


def _bank(camera):
    return bytes(camera.read(BANK, BANK_BYTES))


def _changed(before, after):
    return {hex(at): (before[at], after[at]) for at in range(BANK_BYTES)
            if before[at] != after[at] and at not in BANK_NOISE}


def _picker_rows(camera):
    """(first choice shown, focused choice, captions shown) of the open picker, once two reads a step apart agree:
    the page writes them one after another, so a single read can catch them half written."""
    reads = []

    def settled():
        current = nav.state(camera)
        reads.append((current.picker_top, current.choice,
                      tuple(bytes(label).split(b'\0')[0].decode().strip() for label in current.picker_labels)))
        return len(reads) > 1 and reads[-1] == reads[-2]
    camera.wait_until(settled, 'the picker rows to settle')
    return reads[-1]


def _scale_labels(camera, labels):
    """Note the captions the open picker shows, by choice index; the focused one must be among them."""
    top, choice, shown = _picker_rows(camera)
    shown = [caption for caption in shown if caption]
    assert top <= choice < top + min(len(shown), INFO_SLOTS), (
        'the focused choice is outside the rows shown', choice, top, shown)
    for slot, caption in enumerate(shown):
        assert labels.setdefault(top + slot, caption) == caption, (labels, top, shown)


@movie_recording_inputs
@walkthrough("The Focal lists of AF-C CUSTOM SETTING's scales read and store stock's values on the X-S10",
             role='test')
def afc_scales(camera, guide):
    camera.set_mode_dial('F')
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'AF/MF SETTING'))
    nav.enter_group(camera, 'AF-C CUSTOM SETTING')
    for row, (offset, positions) in AFC_SCALES.items():
        texts, stored = [text for text, _ in positions], [byte for _, byte in positions]
        start = _bank(camera)
        held = stored.index(start[offset])
        labels = {}

        def choose(index, restore=False):
            """Open the list, which stands on the held position, move to `index` and keep it with MENU/OK."""
            before = _bank(camera)
            opened = nav.open_picker(camera, row)
            was = stored.index(before[offset])
            assert opened.choices == len(positions) and opened.picker_current == was == opened.choice, (
                row, opened.choices, opened.picker_current, opened.choice, was)
            _scale_labels(camera, labels)
            assert nav.choice_label(camera) == texts[was], (row, nav.choice_label(camera), texts[was])
            while nav.state(camera).choice != index:
                at = nav.state(camera).choice
                camera.press('down' if index > at else 'up', until=lambda at=at: nav.state(camera).choice != at,
                             description='the choice')
                _scale_labels(camera, labels)
            assert _changed(before, _bank(camera)) == {}, (row, 'a move stored', _changed(before, _bank(camera)))
            with guide.step(f'{row}: on {texts[index]}'):
                pass
            nav.apply_choice(camera, index)
            nav.wait_row_shows(camera, row, texts[index])
            with guide.step(f'{row}: the row after MENU/OK on {texts[index]}'):
                after = _bank(camera)
            assert after[offset] == stored[index], (row, texts[index], after[offset], stored[index])
            assert _changed(start, after) == ({} if restore else {hex(offset): (start[offset], stored[index])}), (
                row, texts[index], _changed(start, after))

        # DISP/BACK on another position stores nothing.
        nav.open_picker(camera, row)
        nav.move_choice(camera, held + 1)
        camera.press('back', until=lambda: nav.state(camera).picker == 0, description='the list to close')
        assert _changed(start, _bank(camera)) == {}, (row, _changed(start, _bank(camera)))
        # Both ends, a position between them, then the position the row held.
        between = len(positions) // 2 + 1
        for index in (0, len(positions) - 1, between):
            if index != held:
                choose(index)
        choose(held, restore=True)
        assert [labels.get(index) for index in range(len(positions))] == texts, (row, labels)
    nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0


# The describing picker's panel (stock_info_picker), in 720x480 screen pixels: its text's left edge, the top of its
# first line and the pitch of its three lines. Each scale's description as stock draws it, two lines.
PANEL_TEXT = (125, 320, 36)
AFC_DESCRIPTIONS = {
    'TRACKING SENSITIVITY': ('SETS THE TRACKING', 'SENSITIVITY ON THE SUBJECT'),
    'AF SPEED': ('ADJUST AF SPEED FROM 11 LEVELS', 'TO OBTAIN SUITABLE EFFECT FOR THE MOVIE'),
}


def _panel_letters(camera, line):
    """The count of letters drawn on text line `line` of the describing picker's panel: the runs of columns with
    ink (the panel's letters and digits stand apart and none has a blank column inside). 0 for a line with no
    ink."""
    left, top, pitch = PANEL_TEXT
    width = 720 - left
    pixels = camera.pixels((left, top + pitch * line, 720, top + pitch * (line + 1)))
    ink = [any(pixels[y * width + x][0] > 130 for y in range(pitch)) for x in range(width)]
    return sum(has and not before for has, before in zip(ink, [False] + ink))


@movie_recording_inputs
@walkthrough("The Focal lists of AF-C CUSTOM SETTING's scales describe them in stock's two lines on the X-S10",
             role='test')
def afc_scale_descriptions(camera, guide):
    camera.set_mode_dial('F')
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'AF/MF SETTING'))
    nav.enter_group(camera, 'AF-C CUSTOM SETTING')
    start = _bank(camera)
    for row, lines in AFC_DESCRIPTIONS.items():
        nav.open_picker(camera, row)
        camera.wait_until(lambda: _panel_letters(camera, 0) > 0, 'the description')
        with guide.step(f'{row}: the description of the scale'):
            letters = [_panel_letters(camera, line) for line in range(3)]
        # Every letter of both lines is drawn (the second AF SPEED line to its last word), and no third line.
        assert letters == [len(line.replace(' ', '')) for line in lines] + [0], (row, letters, lines)
        camera.press('back', until=lambda: nav.state(camera).picker == 0, description='the list to close')
    assert _changed(start, _bank(camera)) == {}, _changed(start, _bank(camera))
    nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0


UI_SETP_START_TIME = 0x418               # the setting of stock's START TIME SETTING list
# The time code's start in the bank: the bytes stock's CURRENT TIME wrote (+0xd0, +0xd1, +0x2e1) and the rest of
# the start time's field (+0x2da to +0x2e1).
TIME_CODE = frozenset((0xd0, 0xd1)) | frozenset(range(0x2da, 0x2e2))
# Bytes stock rewrites when its own menu opens or closes (seen on stock boots with no row key pressed): no setting.
STOCK_MENU_MARKS = frozenset((0x400, 0x8c30, 0x8dab))


def _set(changed):
    """The offsets of a `_changed` result, without the marks of stock's own menu."""
    return {int(at, 16) for at in changed} - STOCK_MENU_MARKS


@movie_recording_inputs
@walkthrough("START TIME SETTING's CURRENT TIME and RESET run from the Focal menu on the X-S10", role='test')
def start_time(camera, guide):
    camera.set_mode_dial('F')
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'TIME CODE SETTING'))
    nav.goto_row(camera, 'START TIME SETTING')
    start = _bank(camera)
    stock_list = lambda: (not nav.page_open(camera) and camera.menu_open()
                          and _stock_setting(camera) == UI_SETP_START_TIME)
    handoff.press_ok(camera, stock_list, "stock's START TIME SETTING list")
    with guide.step("MENU/OK on START TIME SETTING opens stock's list"):
        pass
    assert camera.focal_health().error == 0, camera.focal_health()
    assert _set(_changed(start, _bank(camera))) == set(), _changed(start, _bank(camera))
    # Stock's own keys from here. CURRENT TIME: the time code starts from the clock, the list stays open.
    camera.press('down', until=lambda: camera.cursor_row() == 1, description='CURRENT TIME')
    assert _set(_changed(start, _bank(camera))) == set(), _changed(start, _bank(camera))
    camera.press('menu_ok', until=lambda: _set(_changed(start, _bank(camera))) != set(),
                 description='CURRENT TIME to set the time code')
    with guide.step('MENU/OK on CURRENT TIME sets the time code from the clock'):
        current = _changed(start, _bank(camera))
    assert _set(current) <= TIME_CODE and stock_list(), current
    # RESET: stock asks first, with the cursor on CANCEL; UP is OK.
    camera.press('down', until=lambda: camera.cursor_row() == 2, description='RESET')
    camera.press('menu_ok', until=False, description='START TIME RESET OK?')
    with guide.step('MENU/OK on RESET asks START TIME RESET OK?'):
        asked = _changed(start, _bank(camera))
    assert _set(asked) == _set(current), (asked, current)
    camera.press('up', until=False, description='OK')
    camera.press('menu_ok', until=lambda: _set(_changed(start, _bank(camera))) == set(),
                 description='RESET to clear the time code')
    with guide.step('OK there resets the time code'):
        pass
    handoff.leave_stock(camera)
    assert _set(_changed(start, _bank(camera))) == set(), _changed(start, _bank(camera))
    assert camera.focal_health().error == 0


TONE_HIGHLIGHT, TONE_SHADOW = 0x305, 0x307   # the movie pair in the bank: 4 is 0, one more a half step up


def _tone_editor(camera):
    """The tone curve editor's (open, focused value: 0 HIGHLIGHTS, 1 SHADOWS)."""
    return struct.unpack('<II', camera.read(camera.focalized_ui_menu.tone_curve_address, 8))


@movie_recording_inputs
@walkthrough("The movie TONE CURVE row reads and edits the movie tone curve as stock's does on the X-S10",
             role='test')
def tone_curve(camera, guide):
    camera.set_mode_dial('F')
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'IMAGE QUALITY SETTING'))
    nav.goto_row(camera, 'TONE CURVE')
    start = _bank(camera)
    assert (start[TONE_HIGHLIGHT], start[TONE_SHADOW]) == (4, 4), (start[TONE_HIGHLIGHT], start[TONE_SHADOW])
    held = lambda: (_bank(camera)[TONE_HIGHLIGHT], _bank(camera)[TONE_SHADOW])
    changed = lambda: _changed(start, _bank(camera))

    def open_editor():
        camera.press('menu_ok', until=lambda: _tone_editor(camera)[0] == 1, description='the tone curve editor')
        assert _tone_editor(camera) == (1, 0), _tone_editor(camera)   # on HIGHLIGHTS, as stock's screen

    def shadows():
        camera.press('right', until=lambda: _tone_editor(camera)[1] == 1, description='SHADOWS')

    def step(key, wanted):
        camera.press(key, until=lambda: held() == wanted, description=f'{key.upper()} to store {wanted}')

    with guide.step('The movie TONE CURVE row'):
        assert nav.focused(camera) == ('TONE CURVE', 'H 0  S 0'), nav.focused(camera)
    # Each move stores at once: UP the next higher value, DOWN the next lower. DISP/BACK puts both back.
    open_editor()
    step('up', (5, 4))
    shadows()
    step('up', (5, 5))
    step('down', (5, 4))
    step('down', (5, 3))
    with guide.step('HIGHLIGHTS +0.5, SHADOWS -0.5 in the editor'):
        assert changed() == {hex(TONE_HIGHLIGHT): (4, 5), hex(TONE_SHADOW): (4, 3)}, changed()
    camera.press('back', until=lambda: _tone_editor(camera)[0] == 0 and held() == (4, 4),
                 description='DISP/BACK to put both values back')
    nav.wait_row_shows(camera, 'TONE CURVE', 'H 0  S 0')
    with guide.step('DISP/BACK puts both values back'):
        assert changed() == {}, changed()
    # MENU/OK keeps both.
    open_editor()
    step('up', (5, 4))
    shadows()
    step('down', (5, 3))
    camera.press('menu_ok', until=lambda: _tone_editor(camera)[0] == 0, description='MENU/OK to keep the values')
    nav.wait_row_shows(camera, 'TONE CURVE', 'H+0.5  S-0.5')
    with guide.step('MENU/OK keeps both values'):
        assert changed() == {hex(TONE_HIGHLIGHT): (4, 5), hex(TONE_SHADOW): (4, 3)}, changed()
    # Back to the values the guide began with.
    open_editor()
    step('down', (4, 3))
    shadows()
    step('up', (4, 4))
    camera.press('menu_ok', until=lambda: _tone_editor(camera)[0] == 0, description='MENU/OK to keep the values')
    nav.wait_row_shows(camera, 'TONE CURVE', 'H 0  S 0')
    assert changed() == {}, changed()
    nav.close_page(camera)
    assert camera.focal_health().error == 0


MOUNT_LENS = 0x395                       # the lens in use in the bank: 0 LENS 1, 1 LENS 2
UI_SETP_MOUNT_ADAPTOR = 0x13d            # the setting of stock's LENS 1 to LENS 6 list


def _mount_row(camera):
    """The value the MOUNT ADAPTOR SETTING row of the open page shows."""
    nav.rail_to(camera, nav.tab_index(camera, 'IMAGE QUALITY SETTING'))
    nav.goto_row(camera, 'MOUNT ADAPTOR SETTING')
    return nav.focused(camera)[1]


def _mount_lens(camera, key, lens):
    """MENU/OK on the row opens stock's own list, where the cursor row is the lens in use at once and DISP/BACK
    keeps it and leads back to the row."""
    stock_list = lambda: (not nav.page_open(camera) and camera.menu_open()
                          and _stock_setting(camera) == UI_SETP_MOUNT_ADAPTOR)
    handoff.press_ok(camera, stock_list, "stock's MOUNT ADAPTOR SETTING list")
    camera.press(key, until=lambda: _bank(camera)[MOUNT_LENS] == lens, description=f'LENS {lens + 1}')
    handoff.on_the_row(camera, 'back', "DISP/BACK out of stock's list")


@movie_recording_inputs
@walkthrough('The MOUNT ADAPTOR SETTING row reads the focal length of the lens in use on the X-S10', role='test')
def mount_adaptor(camera, guide):
    camera.set_mode_dial('F')
    nav.open_page(camera)
    start = _bank(camera)
    assert start[MOUNT_LENS] == 0, start[MOUNT_LENS]
    with guide.step('At F with LENS 1 in use'):
        assert _mount_row(camera) == '21mm', nav.focused(camera)
    _mount_lens(camera, 'down', 1)
    with guide.step('At F with LENS 2 in use'):
        assert _mount_row(camera) == '24mm', nav.focused(camera)
    assert _set(_changed(start, _bank(camera))) == {MOUNT_LENS}, _changed(start, _bank(camera))
    nav.close_page(camera)
    camera.set_mode_dial('M')
    nav.open_page(camera)
    with guide.step('At M with LENS 2 in use'):
        assert _mount_row(camera) == '24mm', nav.focused(camera)
    _mount_lens(camera, 'up', 0)
    with guide.step('At M with LENS 1 in use'):
        assert _mount_row(camera) == '21mm', nav.focused(camera)
    nav.close_page(camera)
    assert _bank(camera)[MOUNT_LENS] == 0
    assert camera.focal_health().error == 0
