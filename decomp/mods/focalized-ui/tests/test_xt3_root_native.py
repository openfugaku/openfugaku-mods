"""X-T3 5.11 emulator coverage for the Focalized UI root page (T9b): the stock REC menu drawn as
Focal rows, with keypad navigation.

One cold boot of a production SD card with the focalized-ui mod. MENU/OK over REC opens the root
(the root shows its page from the frame step once the GL session runs). The test opens the I.Q.
tab, switches to the SET UP tab through the tab rail, drills into USER SETTING and presses BACK
twice. The labels the page shows are the root's published window (the rows it read from the stock
tables), compared with the stock menu read by a separate boot of the probe mod
(test_xt3_menu_model.stock_tabs); the frames scanned out are saved under out/xt3_root/ (or
$XT3_ROOT_OUT) as PNGs.
"""
import json
import os
import struct
import tempfile
from pathlib import Path

import pytest

from decomp.mods.focalized_ui.tests.test_xt3_menu_model import stock_tabs

ROOT = Path(__file__).resolve().parents[4]
OUT = Path(os.environ.get('XT3_ROOT_OUT', ROOT / 'out' / 'xt3_root'))
ROOT_FIELDS = ('registered opens closes active error key_events last_key last_phase steps '
               'gl_state show_tries open_result shown').split()
STATE_FIELDS = ('tab row top rail depth rows page pages tabs window_count picker choices choice picker_top '
                'property choice_key value apply_count apply_refused virt').split()
LABEL, WINDOW, TABS = 48, 9, 8
SET_UP, PER_PAGE, REC_TABS = 5, 8, 6
# Times value_picker_flow closes the page: it reopens it to see each applied value persist.
VALUE_PICKER_CLOSES = 7
# The X-T3 theme title band (title_background), drawn on every titled page.
TITLE_RGB = (15, 15, 15)
# The stock focused row's flat highlight, the accent bars at its left (red; blue in SET UP), the
# list's own background, the dimmed gray of a disabled row, and the gray of the title band and guide.
HIGHLIGHT_RGB = (180, 180, 180)
BAR_RED_RGB, BAR_BLUE_RGB = (185, 16, 0), (0, 90, 220)
ROW_RGB = (25, 25, 25)
DISABLED_RGB = (100, 100, 100)
TITLE_INK_RGB = (160, 160, 160)

pytestmark = [pytest.mark.slow, pytest.mark.focalized_ui_cpu_seconds(3000),
              pytest.mark.timeout(3000)]


def text(raw):
    return raw.split(b'\0', 1)[0].decode('utf-8')


def root_probe(camera):
    data = camera.read(camera.mod_address('Focalized_xt3RootProbe'), 4 * len(ROOT_FIELDS))
    return dict(zip(ROOT_FIELDS, struct.unpack(f'<{len(ROOT_FIELDS)}I', data)))


def menu_state(camera):
    size = 4 * len(STATE_FIELDS) + LABEL * (1 + TABS + 2 * WINDOW) + WINDOW + LABEL * WINDOW
    data = camera.read(camera.mod_address('Focalized_xt3MenuState'), size)
    state = dict(zip(STATE_FIELDS, struct.unpack_from(f'<{len(STATE_FIELDS)}I', data)))
    at = 4 * len(STATE_FIELDS)

    def strings(count):
        nonlocal at
        out = [text(data[at + i * LABEL:at + (i + 1) * LABEL]) for i in range(count)]
        at += count * LABEL
        return out
    state['title'] = strings(1)[0]
    state['tab_titles'] = strings(TABS)
    state['labels'] = strings(WINDOW)[:state['window_count']]
    state['values'] = strings(WINDOW)[:state['window_count']]
    state['opens'] = list(data[at:at + state['window_count']])
    at += WINDOW
    state['picker_labels'] = strings(WINDOW)
    return state


@pytest.fixture(scope='module')
def camera():
    from emulator.viewer.camera_catalog import CameraCatalog
    from emulator.viewer.xt3_511.card import CardBuild
    from tools.sd_boot import xp4_mods
    OUT.mkdir(parents=True, exist_ok=True)
    work = tempfile.mkdtemp(prefix='xt3-root-', dir=OUT)
    mods, card = Path(work) / 'mods', Path(work) / 'card'
    xp4_mods.request_build('xt3-511', ['fujimod', 'focalized-ui'], mods)
    xp4_mods.compose_sd_card('xt3-511', mods, card, packing='packed', variant='production', sd_card_read='rom')
    catalog = CameraCatalog.load('xt3-511')
    inventory = CardBuild.load(card, mods, firmware_id=catalog.data['firmware_id'],
                               firmware_sha256=catalog.data['firmware_sha256'])
    return catalog.implementation('camera')(inventory, Path(work) / 'run', catalog=catalog)


REDRAW_QUIET = 300_000_000
KEY_LIST, KEY_LIST_STRIDE, FIRST_TAB_KEY = 0x135f3f8, 8, 0x49


def stock_table(camera, key):
    """The address of a stock menu table found through the key list (u16 key, pad, pointer)."""
    for index in range(512):
        entry, table = struct.unpack('<HxxI', camera.read(KEY_LIST + KEY_LIST_STRIDE * index, 8))
        if table == 0:
            break
        if entry == key:
            return table
    raise AssertionError(f'no stock table for key {key:#x}')


class ActivityCounter:
    """Entries of stock's user-activity reset (the target's ui_activity_reset: it clears and re-arms
    the power-save and auto-dim timer) and of its display-off policy (ui_display_off_policy) on
    either core, counted at the instruction point."""

    def __init__(self, camera):
        target = json.loads((ROOT / 'decomp' / 'mods' / 'targets' / 'xt3-511.json').read_text())
        self.entry = int(target['symbols']['ui_activity_reset'], 16)
        self.policy_entry = int(target['symbols']['ui_display_off_policy'], 16)
        self.count = 0
        self.policy_count = 0
        board = camera.board
        board.instruction_observer = self._hit
        for core in range(len(board.cpus)):
            board.instruction_points(core, sorted([self.entry, self.policy_entry]))

    def _hit(self, _cpu, _core, pc):
        if pc == self.entry:
            self.count += 1
        elif pc == self.policy_entry:
            self.policy_count += 1
        return None


def shot(camera, name):
    """Save the LCD frame once the page has finished redrawing (the render outlasts the
    capture's own quiet interval)."""
    camera.settle(REDRAW_QUIET)
    camera.capture().save(str(OUT / name))


POPUP_HIGHLIGHT_RGB, POPUP_STORED_RGB = (163, 163, 163), (90, 90, 90)
SLOT_TOP, SLOT_PITCH, SLOTS = 34, 48, 8


def thumb_pixels(camera):
    """Pixels of the scroll thumb's column below the title band: the persistent thumb Focalized
    UI's X-T3 lists draw at the right edge only while their content exceeds the window. The flat
    gray of the focused row's highlight (HIGHLIGHT_RGB) runs to the screen's right edge and is not
    the thumb; the thumb over it is lighter. The popup picker's highlight is POPUP_HIGHLIGHT_RGB."""
    column = camera.pixels((712, 60, 713, 444))
    return sum(1 for r, g, b in column if r >= 120 and abs(r - g) < 4 and abs(g - b) < 4 and
               (r, g, b) not in (HIGHLIGHT_RGB, POPUP_HIGHLIGHT_RGB))


def scanout_color(pixel, rgb):
    """The display transfer can round an opaque color by one channel value."""
    return all(abs(actual - expected) <= 1 for actual, expected in zip(pixel, rgb))


def assert_focused_row(camera, bar_rgb, opens):
    """The first row focused as stock draws it: a flat highlight x119..719, y63..104, the accent bar
    x113..118 of the same height, the row's background around them, and the black triangle
    (x698..706) on a row that opens something."""
    def px(x, y):
        return camera.pixels((x, y, x + 1, y + 1))[0]
    assert (px(119, 63), px(420, 104), px(719, 80), px(420, 80)) == (HIGHLIGHT_RGB,) * 4
    assert (px(420, 62), px(420, 105), px(118, 62), px(118, 105)) == (ROW_RGB,) * 4
    accents = (px(113, 63), px(118, 104), px(115, 80))
    assert all(scanout_color(pixel, bar_rgb) for pixel in accents), accents
    assert (px(112, 80), px(112, 63)) == (ROW_RGB,) * 2
    chevron = [px(x, 84) for x in range(698, 707)]
    assert (sum(scanout_color(pixel, (0, 0, 0)) for pixel in chevron) >= 8) == opens, chevron
    assert [px(x, 84) for x in range(707, 710)] == [HIGHLIGHT_RGB] * 3


def assert_guide_and_title(camera):
    """The title band's text and the BACK EXIT guide below the list are drawn in stock's gray."""
    def drawn(box, rgb):
        return camera.pixels(box).count(rgb) >= 40
    camera.wait_until(lambda: drawn((160, 15, 480, 45), TITLE_INK_RGB), 'the title text')
    camera.wait_until(lambda: drawn((600, 15, 660, 45), TITLE_INK_RGB), 'the page counter')
    camera.wait_until(lambda: drawn((520, 444, 660, 480), (140, 140, 140)), 'the BACK EXIT guide')
    assert camera.pixels((300, 450, 301, 451))[0] == TITLE_RGB, 'the guide band'


def without_glyph(title):
    """A stock tab title without its leading private-use icon glyph and spaces."""
    return title.lstrip(''.join(chr(c) for c in range(0xe000, 0xf900))).strip()


def assert_window(state, tab):
    """The rows the page shows are the model's rows from `top`, in order, with their values."""
    entries = list(stock_tabs()[tab]['entries'])
    if tab == SET_UP:  # FocalUI's FUJIMOD SET-UP row ends the tab (the stock tables have none)
        entries.append(dict(label='FUJIMOD SET-UP', value='', opens=True))
    assert state['rows'] == len(entries), (state['rows'], len(entries))
    shown = entries[state['top']:state['top'] + state['window_count']]
    assert state['labels'] == [e['label'] for e in shown], (state['labels'], shown)
    assert state['values'] == [e['value'] for e in shown], (state['values'], shown)
    assert state['opens'] == [int(e['opens']) for e in shown]
    assert state['window_count'] == min(PER_PAGE, len(entries) - state['top'])


def settle_state(camera, predicate, description):
    camera.wait_until(lambda: predicate(menu_state(camera)), description)
    return menu_state(camera)


def test_xt3_root_menu(camera):
    probe = root_probe(camera)
    assert probe['registered'] == 1 and probe['error'] == 0, probe
    shot(camera, 'rec_stock.png')
    assert camera.menu_open() == 0 and camera.mode() == 3, camera.state()

    # Open: the real MENU/OK button over REC takes the stock menu over: the key filter consumes
    # it, so the stock menu never opens under the page. The page is shown once the GL session runs.
    camera.press('menu_ok', until=lambda: root_probe(camera)['shown'] == 1, description='the root page to show')
    probe = root_probe(camera)
    assert probe['opens'] == 1 and probe['active'] == 1 and probe['error'] == 0, probe
    assert camera.menu_open() == 0 and camera.mode() == 3, camera.state()
    camera.wait_until(lambda: camera.pixels((400, 4, 401, 5))[0] == TITLE_RGB, 'the root title band')
    state = menu_state(camera)
    assert state['tab'] == 0 and state['depth'] == 0 and state['rail'] == 0, state
    tabs = stock_tabs()
    # The rail lists the tabs the stock menu shows over REC: no empty tab (MY MENU without items)
    # and no PLAYBACK MENU.
    assert state['tabs'] == len(tabs) == REC_TABS, (state['tabs'], tabs)
    for tab in range(state['tabs']):
        # The rail shows the title after its icon glyph.
        assert state['tab_titles'][tab] == without_glyph(tabs[tab]['title']) != '', tab
    assert 'PLAYBACK' not in [t['name'] for t in tabs] and all(t['rows'] for t in tabs)
    assert_window(state, 0)
    assert 'IMAGE SIZE' in state['labels']
    shot(camera, 'iq_tab.png')
    assert_focused_row(camera, BAR_RED_RGB, opens=True)
    assert_guide_and_title(camera)
    # B & W ADJ. is not choosable outside the monochrome simulations: its label and value show
    # dimmed (the value 0), nothing brighter than the stock gray.
    disabled = next(i for i, label in enumerate(state['labels']) if label.startswith('B & W ADJ.'))
    top = 60 + 48 * disabled
    label_ink = [p[0] for p in camera.pixels((130, top + 8, 500, top + 40)) if p[0] > 60]
    assert label_ink and max(label_ink) <= DISABLED_RGB[0] + 1, max(label_ink or [0])
    assert state['values'][disabled] == '0', state['values']
    value_ink = [p[0] for p in camera.pixels((520, top + 8, 700, top + 40)) if p[0] > 60]
    assert value_ink and max(value_ink) <= DISABLED_RGB[0] + 1, max(value_ink or [0])
    assert thumb_pixels(camera) >= 60, 'the long I.Q. list has no scroll thumb'

    # Every key the page consumes resets stock's idle timer (the power-save and auto-dim timer).
    activity = ActivityCounter(camera)
    camera.press('left', until=lambda: menu_state(camera)['rail'] == 1, description='the rail focus')
    assert activity.count >= 1, activity.count
    assert activity.policy_count >= 1, activity.policy_count
    seen, seen_policy = activity.count, activity.policy_count
    camera.press('right', until=lambda: menu_state(camera)['rail'] == 0, description='the row focus')
    assert activity.count > seen, (activity.count, seen)
    assert activity.policy_count > seen_policy, (activity.policy_count, seen_policy)

    # LEFT focuses the tab rail; DOWN steps to the SET UP tab; RIGHT returns to the rows.
    camera.press('left', until=lambda: menu_state(camera)['rail'] == 1, description='the rail focus')
    for tab in range(1, SET_UP + 1):
        camera.press('down', until=lambda tab=tab: menu_state(camera)['tab'] == tab,
                     description=f'tab {tab}')
    camera.press('right', until=lambda: menu_state(camera)['rail'] == 0, description='the row focus')
    state = menu_state(camera)
    assert state['tab'] == SET_UP and state['row'] == 0 and state['depth'] == 0, state
    assert_window(state, SET_UP)
    assert state['labels'][0] == 'USER SETTING', state
    shot(camera, 'set_up_tab.png')
    assert_focused_row(camera, BAR_BLUE_RGB, opens=True)
    assert thumb_pixels(camera) >= 60, 'the long SET UP list has no scroll thumb'

    # DOWN moves the row selection, UP moves it back.
    camera.press('down', until=lambda: menu_state(camera)['row'] == 1, description='the next row')
    camera.press('up', until=lambda: menu_state(camera)['row'] == 0, description='the first row')

    # OK on the USER SETTING group drills into its rows.
    camera.press('menu_ok', until=lambda: menu_state(camera)['depth'] == 1, description='the group list')
    state = menu_state(camera)
    assert state['title'] == 'USER SETTING' and state['rail'] == 0, state
    assert state['rows'] > 0 and state['window_count'] > 0, state
    shot(camera, 'user_setting_group.png')
    stock = camera.menu_table(stock_table(camera, FIRST_TAB_KEY + SET_UP))[0]
    stock_group = camera.menu_table(stock['child'])
    assert state['rows'] == len(stock_group), (state['rows'], len(stock_group))
    # USER SETTING's first rows; AREA SETTING shows no value of its own.
    assert [without_glyph(label) for label in state['labels'][:4]] == [
        'FORMAT', 'AREA SETTING', 'DATE/TIME', 'TIME DIFFERENCE'], state
    assert all(state['labels'][:8]), state['labels']
    assert state['values'][1] == '', state['values']
    group_rows = state['rows']

    # BACK leaves the group.
    camera.press('back', until=lambda: menu_state(camera)['depth'] == 0, description='the tab list')
    state = menu_state(camera)
    assert state['tab'] == SET_UP and state['row'] == 0, state
    assert root_probe(camera)['closes'] == 0

    # The value picker over the same page session (the page closes and reopens in between).
    value_picker_flow(camera)

    # BACK closes the page.
    close_page(camera)
    probe = root_probe(camera)
    assert probe['closes'] == VALUE_PICKER_CLOSES + 1 and probe['error'] == 0, probe
    assert camera.menu_open() == 0 and camera.mode() == 3, camera.state()
    shot(camera, 'closed.png')
    (OUT / 'root_state.json').write_text(json.dumps(dict(group_rows=group_rows, probe=probe), indent=1))


def open_page(camera):
    closes = root_probe(camera)['closes']
    camera.press('menu_ok', until=lambda: root_probe(camera)['active'] == 1 and menu_state(camera)['tab'] == 0,
                 description='the root page to open')
    try:
        camera.wait_until(lambda: camera.pixels((400, 4, 401, 5))[0] == TITLE_RGB, 'the root title band',
                          instruction_limit=2_000_000_000)
    except TimeoutError:
        print('OPEN FAILED', root_probe(camera), menu_state(camera))
        raise
    assert root_probe(camera)['closes'] == closes


def close_page(camera):
    closes = root_probe(camera)['closes']
    while menu_state(camera)['depth'] or menu_state(camera)['picker']:
        # Focal keeps stock's menu closed, so BACK shows only in Focal's own state.
        before = (menu_state(camera)['depth'], menu_state(camera)['picker'])
        camera.press('back', until=lambda: (menu_state(camera)['depth'], menu_state(camera)['picker']) != before,
                     description='BACK out of the picker or group')
    title_band = (160, 0, 560, 45)
    title = camera.pixels(title_band)
    camera.press('back', until=lambda: root_probe(camera)['closes'] == closes + 1,
                 description='the page to close')
    camera.wait_until(lambda: camera.mod_value('xpp_osd_publish_active_record') == 0
                      and camera.pixels(title_band) != title, 'the stock view to return')
    assert camera.menu_open() == 0 and camera.mode() == 3, camera.state()


def focus_row(camera, tab, row):
    """From a freshly opened page: the tab through the rail, then the row."""
    if tab:
        camera.press('left', until=lambda: menu_state(camera)['rail'] == 1, description='the rail focus')
        for step in range(1, tab + 1):
            camera.press('down', until=lambda step=step: menu_state(camera)['tab'] == step,
                         description=f'tab {step}')
        camera.press('right', until=lambda: menu_state(camera)['rail'] == 0, description='the row focus')
    for step in range(1, row + 1):
        camera.press('down', until=lambda step=step: menu_state(camera)['row'] == step,
                     description=f'row {step}')


def open_picker(camera, tab, row, label):
    entry = stock_tabs()[tab]['entries'][row]
    assert entry['label'] == label, entry
    focus_row(camera, tab, row)
    state = menu_state(camera)
    assert state['labels'][state['row'] - state['top']] == label, state
    camera.press('menu_ok', until=lambda: menu_state(camera)['picker'] == 1, description='the value picker')
    state = menu_state(camera)
    assert state['property'] == entry['property'] and state['choices'] >= 2, (state, entry)
    return entry, state


def assert_popup(camera, state, stored=None):
    """The picker drawn as the stock X-T3's popup: a black frame at x264, the triangle at the screen's
    middle, slots at a 48 pixel pitch with the choices centered when fewer than 8, the focused slot's
    accent bar x304..310 and gray 163 highlight to the right edge, and the value in use (`stored`, an
    index into the window) marked by a gray 90 bar x304..310 in the same column."""
    def px(x, y):
        return camera.pixels((x, y, x + 1, y + 1))[0]
    shown = min(state['choices'], SLOTS)
    lead = (SLOTS - shown) // 2 if shown < SLOTS else 0
    focus = state['choice'] - state['picker_top']
    top = SLOT_TOP + SLOT_PITCH * (lead + focus) + 5
    assert scanout_color(px(270, 200), (0, 0, 0)), 'the popup frame'
    assert scanout_color(px(500, SLOT_TOP), (0, 0, 0))
    assert px(500, SLOT_TOP + 2) == (40, 40, 40), 'the first separator'
    assert scanout_color(px(500, SLOT_TOP + SLOT_PITCH * SLOTS), (0, 0, 0)), 'the separator closing the last slot'
    assert all(scanout_color(px(306, y), BAR_RED_RGB) for y in (top, top + 41)), 'the focused accent'
    assert px(700, top) == px(700, top + 41) == POPUP_HIGHLIGHT_RGB, 'the focused slot'
    assert px(306, top - 1) == ROW_RGB and px(306, top + 42) == ROW_RGB
    assert max(px(x, 229)[0] for x in range(288, 295)) >= 120, 'the triangle at the middle'
    if shown < SLOTS:  # the slots above the choices are empty
        assert px(700, SLOT_TOP + 20) == ROW_RGB and px(306, SLOT_TOP + 20) == ROW_RGB
    if stored is not None and stored != focus:
        mark = SLOT_TOP + SLOT_PITCH * (lead + stored) + 9
        assert px(306, mark + 10) == POPUP_STORED_RGB and px(311, mark + 10) == ROW_RGB, 'the stored bar'
        assert px(306, mark - 1) == ROW_RGB and px(306, mark + 34) == ROW_RGB


def focused_choice(state):
    """The caption of the focused choice: the picker's window starts at picker_top."""
    return without_glyph(state['picker_labels'][state['choice'] - state['picker_top']])


def choose_label(camera, wanted):
    """Move the picker's focus to the choice captioned `wanted` (the list draws its window from picker_top)."""
    for _ in range(menu_state(camera)['choices']):
        state = menu_state(camera)
        if focused_choice(state) == wanted:
            return state
        before = state['choice']
        camera.press('down', until=lambda before=before: menu_state(camera)['choice'] != before,
                     description='the next choice')
    raise AssertionError(f'no choice {wanted}')


def row_value(state):
    return without_glyph(state['values'][state['row'] - state['top']])


def apply_and_check(camera, tab, row, label, original, target, name):
    """Open the row's picker, apply `target`, and check the page and the stock value; then close
    the page and reopen it to see the value persisted."""
    entry, state = open_picker(camera, tab, row, label)
    assert focused_choice(state) == original, state['picker_labels']
    old_key, before_count = state['value'], state['apply_count']
    assert state['choice_key'] == old_key
    shot(camera, f'{name}_picker.png')
    assert_popup(camera, state)
    assert thumb_pixels(camera) == 0, 'a picker of two choices draws a scroll thumb'
    # BACK cancels without applying.
    choose_label(camera, target)
    camera.press('back', until=lambda: menu_state(camera)['picker'] == 0, description='the picker to cancel')
    state = menu_state(camera)
    assert state['value'] == old_key and state['apply_count'] == before_count and \
        row_value(state) == original, state
    camera.press('menu_ok', until=lambda: menu_state(camera)['picker'] == 1, description='the value picker')
    state = choose_label(camera, target)
    new_key = state['choice_key']
    assert new_key != old_key
    shot(camera, f'{name}_picker_{target.lower().replace(" ", "_")}.png')
    assert_popup(camera, state, stored=[without_glyph(n) for n in state['picker_labels']].index(original))
    count = state['apply_count']
    camera.press('menu_ok', until=lambda: menu_state(camera)['picker'] == 0, description='the choice to apply')
    state = menu_state(camera)
    assert state['apply_count'] == count + 1 and state['apply_refused'] == 0, state
    assert state['value'] == new_key, state
    assert row_value(state) == target, state['values']
    shot(camera, f'{name}_applied.png')
    close_page(camera)
    open_page(camera)
    focus_row(camera, tab, row)
    state = menu_state(camera)
    assert row_value(state) == target, state['values']
    camera.press('menu_ok', until=lambda: menu_state(camera)['picker'] == 1, description='the value picker')
    state = menu_state(camera)
    assert state['value'] == new_key and state['choice_key'] == new_key, state
    return old_key, new_key


def assert_film_picker(camera):
    """The FILM SIMULATION picker drawn as the stock X-T3 does (not a popup): the caption's white name
    band x214..518 y218..262 over the light gray description area to y372, the focused icon's white
    tile and red tick at y240 in the black strip at the right, and the title plate at the top left."""
    def px(x, y):
        return camera.pixels((x, y, x + 1, y + 1))[0]
    assert px(215, 219) == (242, 242, 242) and px(517, 261) == (242, 242, 242), 'the name band'
    assert px(215, 263) == (205, 205, 205) and px(517, 371) == (205, 205, 205), 'the description area'
    assert px(530, 219) == (255, 255, 255) and px(584, 261) == (255, 255, 255), 'the focused icon tile'
    assert scanout_color(px(522, 240), BAR_RED_RGB), 'the red tick'
    assert scanout_color(px(560, 266), (0, 0, 0)), 'the strip'


def film_live_flow(camera):
    """FILM SIMULATION applies as the focus moves and BACK keeps the focused simulation; the
    I.Q. pickers apply nothing until OK and BACK restores (apply_and_check)."""
    open_page(camera)
    entry = stock_tabs()[0]['entries'][3]
    assert entry['label'] == 'FILM SIMULATION', entry
    entry, state = open_picker(camera, 0, 3, 'FILM SIMULATION')
    old_key, count = state['value'], state['apply_count']
    # UP wraps to the last film: the grouped films (ACROS, monochrome) each show their own caption.
    camera.press('up', until=lambda: menu_state(camera)['choice'] == state['choices'] - 1, description='the last film')
    ended = menu_state(camera)
    names = [name for name in ended['picker_labels'] if name]
    assert len(names) == len(set(names)) == 8, names
    camera.press('down', until=lambda: menu_state(camera)['choice'] == 0, description='the first film')
    count = menu_state(camera)['apply_count']  # each focus move applied its film
    camera.press('down', until=lambda: menu_state(camera)['choice'] != state['choice'], description='the next film')
    moved = menu_state(camera)
    assert moved['choice_key'] != old_key and moved['apply_count'] == count + 1, moved
    assert moved['value'] != old_key or moved['apply_refused'] == 0, moved
    shot(camera, 'film_simulation_picker_live.png')
    assert_film_picker(camera)
    camera.press('back', until=lambda: menu_state(camera)['picker'] == 0, description='BACK keeps the film')
    kept = menu_state(camera)
    assert kept['value'] == moved['choice_key'] and kept['apply_count'] == count + 1, kept
    assert kept['value'] != old_key, kept
    # Put the original film back through OK.
    camera.press('menu_ok', until=lambda: menu_state(camera)['picker'] == 1, description='the film picker')
    camera.press('up', until=lambda: menu_state(camera)['choice_key'] == old_key, description='the original film')
    camera.press('menu_ok', until=lambda: menu_state(camera)['picker'] == 0, description='the original to keep')
    assert menu_state(camera)['value'] == old_key
    close_page(camera)


def restore(camera, original, key):
    state = choose_label(camera, original)
    assert state['choice_key'] == key
    camera.press('menu_ok', until=lambda: menu_state(camera)['picker'] == 0, description='the original to apply')
    state = menu_state(camera)
    assert state['value'] == key and state['apply_refused'] == 0, state
    assert row_value(state) == original, state['values']


def value_picker_flow(camera):
    assert root_probe(camera)['error'] == 0
    # Close the page from its current place (a closed page's reopening is the fresh start).
    close_page(camera)
    open_page(camera)

    # I.Q. > IMAGE QUALITY: FINE -> NORMAL, the stock value follows, and it persists across the page.
    old, new = apply_and_check(camera, 0, 1, 'IMAGE QUALITY', 'FINE', 'NORMAL', 'image_quality')
    restore(camera, 'FINE', old)
    close_page(camera)
    open_page(camera)
    focus_row(camera, 0, 1)
    # The RAW qualities are offered as stock offers them: the focus reaches RAW, the fifth choice.
    camera.press('menu_ok', until=lambda: menu_state(camera)['picker'] == 1, description='the quality picker')
    for _ in range(4):
        camera.press('down', until=lambda before=menu_state(camera)['choice']: menu_state(camera)['choice'] != before,
                     description='the next quality')
    assert menu_state(camera)['choice'] == 4 and menu_state(camera)['apply_refused'] == 0, menu_state(camera)
    camera.press('back', until=lambda: menu_state(camera)['picker'] == 0, description='the picker to cancel')
    assert row_value(menu_state(camera)) == 'FINE'
    close_page(camera)

    film_live_flow(camera)

    # SHOOTING > FLICKER REDUCTION: ON/OFF style options from another tab.
    open_page(camera)
    entry = stock_tabs()[2]['entries'][6]
    assert entry['label'] == 'FLICKER REDUCTION', entry
    original = entry['value']
    focus_row(camera, 2, 6)
    camera.press('menu_ok', until=lambda: menu_state(camera)['picker'] == 1, description='the value picker')
    state = menu_state(camera)
    assert state['choices'] >= 2 and focused_choice(state) == original, state
    shot(camera, 'flicker_reduction_picker.png')
    assert thumb_pixels(camera) == 0, 'a short picker draws a scroll thumb'
    # The list shows the focused choice first; the next choice (wrapping) is the one to apply.
    camera.press('down', until=lambda: menu_state(camera)['choice'] != state['choice'],
                 description='the next choice')
    target = focused_choice(menu_state(camera))
    assert target and target != original, target
    camera.press('back', until=lambda: menu_state(camera)['picker'] == 0, description='the picker to cancel')
    close_page(camera)
    open_page(camera)
    old, new = apply_and_check(camera, 2, 6, 'FLICKER REDUCTION', original, target, 'flicker_reduction')
    restore(camera, original, old)
    assert root_probe(camera)['error'] == 0
