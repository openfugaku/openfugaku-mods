"""X-T20 MY MENU SETTING in Focal: ADD ITEMS, the position step, RANK and REMOVE.

Focal draws each page from stock's and lib/menu's live state and forwards every
key; stock (or lib/menu) writes the slot, the check mark and the saved order.
Each case starts from its own fresh camera and its own seeded
FUJIMOD/SETTINGS.JSN, and asserts the stored result: stock's MY MENU selector
slots and the my_menu items in SETTINGS.JSN.

Emulator evidence only. The reference values these cases compare against were
recorded from stock drawing the same flow (FOCALIZED UI hidden) on the cap15
card in work/opencode/xt20-focal-mymenu-setting-01 (part 1).
"""
import json
from pathlib import Path
import struct
import tempfile

import pytest

from decomp.mods.lib.tests import modtest
from tools import firmware_registry as registry
from tools.focalized_ui.observation import ROW_FOCUS, read_observation
from tools import stock_facts

MOD = registry.ROOT / 'decomp/mods/focalized-ui'
TARGET = json.loads((registry.ROOT / 'decomp/mods/targets/xt20-211.json').read_text())
FIRMWARE = 'xt20-211'
STATE_FIELDS = ('tab row top rail rows page pages child_key child_kind raw_row raw_rows'
                ' option_key option_rows option_row option_serial').split()
NODE = int(TARGET['symbols']['menu_node'], 0)
MENU_OPEN = int(TARGET['symbols']['menu_open'], 0)
UI_MODE = int(TARGET['symbols']['ui_mode'], 0)
# Stock table ids (the table headers' own ids, read from the X-T20 2.11 image in
# work/opencode/xt20-focal-mymenu-setting-01/dump_tables.py): SET UP's USER SETTING is
# 241, MY MENU SETTING 322, ADD ITEMS 424, the six group lists 508..513, RANK ITEMS
# 425 and REMOVE ITEMS 426.
SETUP_BASE = 241
SETTING_TABLE = 322
ADD_TABLE = 424
ADD_GROUP_TABLES = [508, 509, 510, 511, 512, 513]
RANK_TABLE = 425
REMOVE_TABLE = 426
REMOVE_CONFIRM_TABLE = 530
ADD_PAGES = [ADD_TABLE] + ADD_GROUP_TABLES
# Stock's persisted MY MENU count and slot bytes, as in lib/menu's test_my_menu.
MENU_BYTES = 0x114c452
EMPTY_SLOT = 0x49
LCD_LAG = 340_000_000

# The page component's own pass counter: the page has drawn its first frame.
PROBE_PASSES = 192

pytestmark = [pytest.mark.slow,
              pytest.mark.focalized_ui_cpu_seconds(240), pytest.mark.timeout(1800)]


def _u32(camera, address):
    return struct.unpack('<I', bytes(camera.board.read_physical(address, 4)))[0]


def node(camera):
    table, key, row = struct.unpack('<IH2xI', bytes(camera.board.read_physical(NODE, 12)))
    tid = 0
    if table:
        tid = struct.unpack('<I', bytes(camera.board.read_physical(table + 0x18, 4)))[0]
    return dict(table=table, id=tid, key=key, row=row,
                shown=struct.unpack('<I', bytes(camera.board.read_physical(NODE + 0x10, 4)))[0],
                states=list(camera.board.read_physical(NODE + 32, 64)))


def state(camera):
    base = camera.symbols['FM_XppFocal_menuState']
    return dict(zip(STATE_FIELDS, struct.unpack(
        f'<{len(STATE_FIELDS)}I', bytes(camera.board.read_physical(base, 4 * len(STATE_FIELDS))))))


def row_keys(camera, table=None):
    """The keys of the rows of the table stock has open."""
    if table is None:
        table = node(camera)['table']
    if not table:
        return []
    rows = _u32(camera, table + 0x10)
    keys = []
    for index in range(64):
        key = _u32(camera, rows + 8 * index)
        if key == 0x7ffffffe:
            break
        keys.append(key)
    return keys


def saved(camera, expected_names):
    """Wait for the settings writer in idle REC after checking the live edit."""
    from fujimod._native.emulator import NativeError

    close_menu(camera)
    until(camera, lambda: camera.board.read_physical(UI_MODE, 1)[0] == 3
          and not _u32(camera, MENU_OPEN), 'idle REC for settings save')
    items = None

    def committed():
        nonlocal items
        try:
            document = json.loads(bytes(camera.board.native.card_read('sd', 'FUJIMOD/SETTINGS.JSN')))
        except NativeError:
            return False
        items = sorted(document['my_menu']['items'], key=lambda item: item['position'])
        return [item['name'] for item in items] == expected_names

    try:
        until(camera, committed, 'MY MENU settings save', limit=160)
    except AssertionError as error:
        raise AssertionError(f'expected {expected_names}, read {items}: {error}') from error
    return items


def until(camera, predicate, label, limit=100):
    for _ in range(limit):
        if predicate():
            return
        camera.run(5_000_000)
        assert camera.board.failure is None, camera.board.failure
    raise AssertionError(f'{label}: mode={camera.board.read_physical(UI_MODE, 1)[0]} '
                         f'open={_u32(camera, MENU_OPEN)} active={active(camera)} '
                         f'node={node(camera)} state={state(camera)}')


def menu_state(camera):
    """Everything a key can move: the stock node and Focal's page."""
    now = node(camera)
    f = state(camera)
    return (now['id'], now['key'], now['row'], _u32(camera, MENU_OPEN),
            f['tab'], f['row'], f['rail'], f['child_key'], f['option_key'])


def press(camera, key, settle=60_000_000):
    """One physical press, as the repository's stock-menu test does
    (`test_my_menu.press_once`): UP/DOWN on USER SETTING take a short press,
    because stock's key repeat turns a longer hold into two rows; elsewhere the
    hold ends as soon as the menu moves, so a held key never repeats. A key the
    scan misses is pressed again by the caller's retry loop."""
    before = menu_state(camera)
    changed = lambda: menu_state(camera) != before
    try:
        if key in ('UP', 'DOWN') and _u32(camera, NODE + 4) == SETUP_BASE:
            for _ in range(3):
                camera.press(key, hold=4_000_000, after=25_000_000)
                camera.run(500_000_000)
                if changed():
                    break
        elif key in ('UP', 'DOWN'):
            camera.press(key, hold=30_000_000, held_until=changed, until=changed)
        else:
            camera.press(key, hold=11_000_000 if key == 'DISP_B' else 15_000_000,
                         after=150_000_000, until=changed)
    except TimeoutError:
        # LEFT on the rail and similar no-ops hold their whole budget; the
        # release happened, and the caller checks the state it cares about.
        pass
    for _ in range(45):
        if changed():
            break
        camera.run(10_000_000)
        assert camera.board.failure is None, camera.board.failure
    camera.run(settle // 2)


def rail(camera, tab):
    ensure_page(camera)
    for _ in range(6):
        if state(camera)['rail']:
            break
        press(camera, 'LEFT')
        camera.run(120_000_000)
    for _ in range(20):
        now = state(camera)
        if now['rail'] and now['tab'] == tab:
            break
        press(camera, 'DOWN' if now['tab'] < tab else 'UP')
    if not (state(camera)['rail'] and state(camera)['tab'] == tab):
        raise AssertionError(f'rail {tab}: {state(camera)}')


def row(camera, want):
    """Move the page's cursor to visible row `want`. Focal's page follows stock's
    cursor while stock is the actor on a child page, and moves it itself on a
    section page; either way a press changes one of the two rows. The emulator
    drops a key now and then, so a press that changes nothing is repeated before
    it counts as a stop."""
    for _ in range(40):
        ensure_page(camera)
        now = state(camera)
        if now['row'] == want:
            return
        camera.run(60_000_000)
        for _ in range(4):
            before = (state(camera)['row'], node(camera)['row'])
            press(camera, 'DOWN' if before[0] < want else 'UP')
            for _ in range(30):
                if (state(camera)['row'], node(camera)['row']) != before:
                    break
                camera.run(10_000_000)
            assert camera.board.failure is None, camera.board.failure
            if (state(camera)['row'], node(camera)['row']) != before:
                break
        else:
            raise AssertionError(f'row {want}: no move from state={now} node={node(camera)}')
    raise AssertionError(f'row {want}: state={state(camera)} node={node(camera)}')


def ensure_page(camera):
    """Stock's SET-UP switch can leave its menu-open byte low long enough for the
    page to close itself; MENU on the still-open stock menu reopens it there."""
    if _u32(camera, camera.symbols['FM_XppFocal_probe'] + 12) == 1:
        return
    press(camera, 'EXE_M', 120_000_000)
    for _ in range(160):
        if _u32(camera, camera.symbols['FM_XppFocal_probe'] + 12) == 1:
            return
        camera.run(5_000_000)
    raise AssertionError(f'page does not reopen: state={state(camera)}')


def press_until(camera, key, predicate, label, tries=6):
    ensure_page(camera)
    for _ in range(tries):
        if predicate():
            return
        press(camera, key)
        camera.run(120_000_000)
        assert camera.board.failure is None, camera.board.failure
    if not predicate():
        raise AssertionError(f'{label}: state={state(camera)} node={node(camera)}')


POSITION_TABLE = 425


def open_position(camera):
    press(camera, 'EXE_M')
    until(camera, lambda: node(camera)['id'] == POSITION_TABLE
          and state(camera)['child_key'] == POSITION_TABLE, 'position step')


def place(camera):
    press(camera, 'EXE_M')
    until(camera, lambda: node(camera)['id'] in ADD_PAGES + [SETTING_TABLE]
          and state(camera)['child_key'] == node(camera)['id'], 'return from position step')


def open_child(camera, key, label):
    """OK on the focused row until the page it opens is shown (a key can land
    before the runtime's frame is up and is dropped)."""
    ensure_page(camera)
    for _ in range(4):
        press(camera, 'EXE_M', 200_000_000)
        for _ in range(80):
            if state(camera)['child_key'] == key:
                return
            camera.run(10_000_000)
            assert camera.board.failure is None, camera.board.failure
    raise AssertionError(f'{label}: state={state(camera)} node={node(camera)}')


def active(camera):
    return _u32(camera, camera.symbols['FM_XppFocal_probe'] + 12) == 1


def open_page(camera):
    """Open Focal's menu page. Focal's page opens from REC only; if the camera
    sits in its SET-UP menu (or a menu page failed to open), leave it and press
    MENU again from REC."""
    press(camera, 'EXE_M', 200_000_000)
    for _ in range(250):
        if active(camera):
            return
        camera.run(10_000_000)
    if _u32(camera, MENU_OPEN):
        close_menu(camera)
    press(camera, 'EXE_M', 200_000_000)
    ensure_page(camera)


def open_setting(camera):
    open_page(camera)
    until(camera, lambda: _u32(camera, camera.symbols['FM_XppFocal_probe'] + PROBE_PASSES) > 0,
          'first Focal frame', 400)
    camera.run(LCD_LAG)
    rail(camera, 5)
    press_until(camera, 'RIGHT', lambda: state(camera)['rail'] == 0, 'rows')
    row(camera, 0)                    # USER SETTING
    open_child(camera, SETUP_BASE, 'USER SETTING page')
    row(camera, 4)                    # MY MENU SETTING
    open_child(camera, SETTING_TABLE, 'MY MENU SETTING')
    # Browsing the shared tree is handled by Focal. Entering MY MENU SETTING
    # hands off to the stock editor, which owns its cursor and slot writes.
    until(camera, lambda: node(camera)['id'] == SETTING_TABLE and _u32(camera, MENU_OPEN),
          'stock MY MENU SETTING editor')


def open_add(camera):
    row(camera, 0)
    press(camera, 'EXE_M')
    until(camera, lambda: state(camera)['child_key'] in ADD_PAGES, 'ADD ITEMS')
    return state(camera)['child_key']


def group(camera, index):
    """Show ADD ITEMS' group `index`; stock opens the last used group by itself.
    On the rail (424) the cursor is stock's node row, not Focal's row (which is
    the previewed group's)."""
    target = ADD_GROUP_TABLES[index]
    if state(camera)['child_key'] not in ADD_PAGES:
        open_add(camera)
    if state(camera)['child_key'] != target:
        if state(camera)['child_key'] != ADD_TABLE:
            press(camera, 'LEFT')
            until(camera, lambda: state(camera)['child_key'] == ADD_TABLE, 'ADD ITEMS rail')
        for _ in range(12):
            now = node(camera)
            if now['id'] == ADD_TABLE and now['row'] == index:
                break
            press(camera, 'DOWN' if now['row'] < index else 'UP')
        press(camera, 'RIGHT')
        until(camera, lambda: state(camera)['child_key'] == target, f'group {index}')
    return target


def back_to_setting(camera):
    for _ in range(6):
        if state(camera)['child_key'] == SETTING_TABLE:
            return
        press(camera, 'DISP_B')
    raise AssertionError(f'back to MY MENU SETTING: {state(camera)}')


def first_stock_candidate(camera, used_rows):
    """Stock leaves a checked row's node state at zero, so track added rows separately."""
    current = node(camera)
    keys = row_keys(camera)
    for index, key in enumerate(keys):
        if index not in used_rows and key < 0x100 and current['states'][index] == 0:
            return index
    raise AssertionError(f'no available stock candidate: {current}, {keys}, {used_rows}')


def boot(tmp_path, files):
    from emulator.boards.boot_profile import resolve_boot
    from fujimod.emulator.board import make_board
    from tools.emulator.prepare.xpp import card_definition
    from tools.sd_boot.xpp_mods import compose_card
    from decomp.mods.lib.menu.xpp.tests.xt20_camera import Camera  # noqa: E402

    build = modtest.shared('xt20-211-tests')
    manifest = json.loads((build / 'manifest.json').read_text())
    output = Path(tempfile.mkdtemp(prefix='my-menu-setting-', dir=tmp_path))
    compose_card(FIRMWARE, build, output / 'sd-card')
    definition, assets, options = card_definition(
        resolve_boot(FIRMWARE), (output / 'sd-card/ffboot.bin').read_bytes(),
        storage_profile='profile', camera_settings={'setup': 'done', 'language': 'en'},
        card_files=files)
    facts = json.loads(stock_facts.firmware_file(registry.load(FIRMWARE), 'facts.json').read_text())['facts']
    board = make_board(definition, assets)
    board.set_execution_policy('exact')
    camera = Camera(board, facts, options['xpp_adc']['samples'])
    camera.symbols = {name: int(value, 0) for name, value in
                      {**TARGET['symbols'], **manifest['symbols']}.items()}
    camera.focus_manual()
    camera.run(400_000_000)
    return camera


def focus_identity(build, suffix):
    """The registered item identity (its settings declaration name) whose manifest
    identity ends with `suffix`."""
    menu = json.loads((build / 'menu-manifest.json').read_text())
    for item in menu['items']:
        if item.get('identity', '').endswith(suffix) and 'menu' in item.get('surfaces', []):
            return item['identity'].split('/')[-1]
    raise AssertionError(f'no menu item {suffix}')


@pytest.fixture(scope='module')
def identities():
    build = modtest.shared('xt20-211-tests')
    return {
        'value': focus_identity(build, 'peaking_style_item'),
        'colors': focus_identity(build, 'peaking_colors_item'),
        'bw': focus_identity(build, 'peaking_bw_item'),
    }


def seed(items):
    return json.dumps({'my_menu': {'items': items}}).encode()


def close_menu(camera):
    for _ in range(8):
        if not _u32(camera, MENU_OPEN):
            return
        press(camera, 'DISP_B')


def my_menu(camera):
    """Open the Focal MY MENU tab, whose native cursor may stay parked on the rail."""
    close_menu(camera)
    until(camera, lambda: camera.board.read_physical(UI_MODE, 1)[0] == 3, 'return to REC')
    open_page(camera)
    until(camera, lambda: _u32(camera, camera.symbols['FM_XppFocal_probe'] + PROBE_PASSES) > 0,
          'first Focal frame', 400)
    if state(camera)['tab'] != 6:
        rail(camera, 6)
    if state(camera)['rail']:
        press(camera, 'RIGHT')
    until(camera, lambda: state(camera)['tab'] == 6 and not state(camera)['rail']
          and state(camera)['rows'] > 0, 'Focal MY MENU tab')
    return state(camera)['rows']


def stock_slots(camera):
    return bytes(camera.board.read_physical(MENU_BYTES + 1, 16))


def test_add_a_stock_item_stores_its_slot(tmp_path):
    camera = boot(tmp_path, {'FUJIMOD/SETTINGS.JSN': seed([])})
    try:
        open_setting(camera)
        def editor_is_drawn():
            seen = read_observation(camera.board, camera.symbols, complete=False)
            return (seen is not None and seen.title.utf8 == b'MY MENU SETTING'
                    and seen.list and seen.row_count == 3)

        until(camera, editor_is_drawn, 'shared MY MENU SETTING page')
        before = stock_slots(camera)
        assert before == bytes([EMPTY_SLOT]) * 16
        group(camera, 0)
        def category_is_drawn():
            seen = read_observation(camera.board, camera.symbols, complete=False)
            return (seen is not None and seen.list and seen.row_count > 0
                    and seen.tab_count == len(ADD_GROUP_TABLES) and seen.tab == 0 and not seen.rail)

        until(camera, category_is_drawn, 'shared ADD ITEMS category rail')
        open_position(camera)
        place(camera)
        assert my_menu(camera) == 1
        after = stock_slots(camera)
        assert after[0] != EMPTY_SLOT and after[1:] == before[1:], after.hex()
        assert saved(camera, []) == []
    finally:
        camera.board.close()


def test_add_a_mod_item_keeps_stock_slots(tmp_path, identities):
    camera = boot(tmp_path, {'FUJIMOD/SETTINGS.JSN': seed([])})
    try:
        open_setting(camera)
        initial_slots = stock_slots(camera)
        group(camera, 1)
        seen = read_observation(camera.board, camera.symbols, complete=False)
        for index in reversed(range(seen.row_count)):
            if seen.row_status[index] & ROW_FOCUS:
                row(camera, index)
                focused = read_observation(camera.board, camera.symbols, complete=False)
                if focused.focused_label.utf8 == b'B&W VIEW':
                    break
        else:
            pytest.fail('B&W VIEW is missing from AF/MF ADD ITEMS')
        chosen = row_keys(camera)[state(camera)['row']]
        open_position(camera)
        place(camera)
        assert my_menu(camera) == 1
        assert stock_slots(camera) == initial_slots
        table = camera.symbols['xpp_menu_my_menu_table']
        assert row_keys(camera, table) == [chosen]
        assert saved(camera, [identities['bw']]) == [{'name': identities['bw'], 'position': 0}]
    finally:
        camera.board.close()


def test_rank_reorders_the_mod_items(tmp_path, identities):
    names = [identities['value'], identities['bw']]
    camera = boot(tmp_path, {'FUJIMOD/SETTINGS.JSN': seed(
        [{'name': names[0], 'position': 3}, {'name': names[1], 'position': 4}])})
    try:
        open_setting(camera)
        press(camera, 'DOWN')
        until(camera, lambda: state(camera)['row'] == 1, 'RANK ITEMS row')
        press(camera, 'EXE_M')
        until(camera, lambda: state(camera)['child_key'] == RANK_TABLE, 'RANK ITEMS')
        row(camera, 0)
        before = row_keys(camera)
        assert len(before) == 2, before
        press(camera, 'DOWN')
        until(camera, lambda: row_keys(camera) == before[::-1], 'live rank order')
        items = saved(camera, names[::-1])
        assert items[0]['position'] < items[1]['position'], items
    finally:
        camera.board.close()


def test_remove_drops_a_mod_item(tmp_path, identities):
    names = [identities['value'], identities['colors']]
    camera = boot(tmp_path, {'FUJIMOD/SETTINGS.JSN': seed(
        [{'name': names[0], 'position': 2}, {'name': names[1], 'position': 3}])})
    try:
        open_setting(camera)
        empty = stock_slots(camera)
        group(camera, 0)
        open_position(camera)
        place(camera)
        until(camera, lambda: stock_slots(camera) != empty, 'stock item saved')
        back_to_setting(camera)
        row(camera, 2)
        open_child(camera, REMOVE_TABLE, 'REMOVE ITEMS')
        row(camera, 0)
        press(camera, 'EXE_M')
        until(camera, lambda: node(camera)['id'] == REMOVE_CONFIRM_TABLE, 'stock confirmation')
        press(camera, 'DOWN')
        until(camera, lambda: node(camera)['id'] == REMOVE_CONFIRM_TABLE
              and node(camera)['row'] == 1, 'select REMOVE')
        press(camera, 'EXE_M')
        until(camera, lambda: node(camera)['id'] in (SETTING_TABLE, REMOVE_TABLE),
              'leave stock confirmation')
        assert stock_slots(camera) == empty, stock_slots(camera).hex()
        if node(camera)['id'] == SETTING_TABLE:
            # Stock exits REMOVE ITEMS after removing its last slot.
            row(camera, 2)
            open_child(camera, REMOVE_TABLE, 'REMOVE ITEMS after stock removal')
        until(camera, lambda: state(camera)['child_key'] == REMOVE_TABLE and state(camera)['rows'] == 2,
              'stock item removed from mixed list')
        row(camera, 0)
        before = row_keys(camera)
        assert len(before) == 2, before
        press(camera, 'EXE_M')
        until(camera, lambda: row_keys(camera) == before[1:], 'live mod removal')
        saved(camera, [names[1]])
        assert my_menu(camera) == 1
    finally:
        camera.board.close()


def test_a_full_my_menu_lists_sixteen_and_refuses_more(tmp_path, identities):
    names = [identities['value'], identities['colors'], identities['bw']]
    camera = boot(tmp_path, {'FUJIMOD/SETTINGS.JSN': seed(
        [{'name': name, 'position': index} for index, name in enumerate(names)])})
    try:
        open_setting(camera)
        used_rows = set()
        for added in range(16 - len(names)):
            group(camera, 0)
            candidate = first_stock_candidate(camera, used_rows)
            row(camera, candidate)
            open_position(camera)
            assert state(camera)['rows'] == added + 1, state(camera)
            place(camera)
            used_rows.add(candidate)
            until(camera, lambda: sum(key != EMPTY_SLOT for key in stock_slots(camera))
                  == added + 1, 'added stock slot stored')
        if state(camera)['child_key'] == SETTING_TABLE:
            open_add(camera)
        full_slots = stock_slots(camera)
        press(camera, 'EXE_M')
        assert state(camera)['child_key'] in ADD_PAGES, state(camera)
        assert stock_slots(camera) == full_slots
        back_to_setting(camera)
        row(camera, 1)
        open_child(camera, RANK_TABLE, 'RANK ITEMS full')
        assert state(camera)['rows'] == 16, state(camera)
        assert my_menu(camera) == 16
    finally:
        camera.board.close()
