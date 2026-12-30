"""Registered mod rows in MY MENU, its edit screens, and its card-backed state."""
import struct
import json
from pathlib import Path

import pytest

from tools import firmware_registry as registry
from decomp.mods.lib.menu.xpp.tests.xt20_camera import Camera, FIRMWARE, available
from decomp.mods.lib.menu.xpp.tests.xt20_menu import NODE, leave_menu, menu_state
from decomp.mods.lib.menu.xpp.tests.test_setup_list import TAB_BAR
from tools import stock_facts

pytestmark = pytest.mark.skipif(available() is not None, reason='needs xt20-211 and Arm GNU 13.2.Rel1')

TEST_DIR = Path(__file__).resolve().parent
MODS_DIR = Path(__file__).resolve().parents[4]
ASPECT_MOD = MODS_DIR / 'aspect-ratio' / 'xpp'
SETUP_MOD = TEST_DIR / 'date_folders_test'
CATALOG_MOD = TEST_DIR / 'catalog_test'
LISTS_MOD = TEST_DIR / 'lists_test'

MENU_BYTES = 0x114c452
MENU_BYTES_SIZE = 17
SETTINGS_BANK = 0x114c36c
SETTINGS_BANK_SIZE = 0x1728
SETTINGS_BANK_COUNT = 3
STATUS_REC_MENU_OFFSET = 0x16fc
MY_MENU_EMPTY_SLOT = 0x49
SEG5_IRQ_TABLE = 0xfd65fc
# Segment 5 code and data as loaded (stock handlers live here).
SEG5_CODE = (0xb51000, 0xf87000)
# Segment 6 as decompressed (recording pipeline drivers register handlers here too).
SEG6_CODE = (0x1384000, 0x1a35000)
SEG5_IRQ_TABLE_ENTRIES = 0x100
SEG5_IRQ_TABLE_ENTRY_SIZE = 0x10
MY_MENU_TAB = 6
MY_MENU_KEY = 52
USER_SETTING_TABLE_ID = 241
MY_MENU_SETTING_TABLE_ID = 322
MY_MENU_SETTING_KEY = 0x9f
MY_MENU_ADD_TABLE_ID = 424
MY_MENU_ADD_MOVIE_TABLE_ID = 512
MY_MENU_ADD_IMAGE_TABLE_ID = 508
MY_MENU_ADD_SETUP_TABLE_ID = 513
MY_MENU_ADD_LOCATION_TABLE_ID = 425
# The ADD ITEMS rail on screen: the marked row is drawn red in column 8, row k from y = 60 + 54 k.
RAIL_COLUMN = 8
RAIL_TOP = 60
RAIL_ROW_HEIGHT = 54
# MY MENU tab rows on screen: row k spans y = 62 + 48 k .. 106 + 48 k; labels start at x = 130.
TAB_ROW_TOP = 62
TAB_ROW_HEIGHT = 48
# MY MENU holds sixteen items; the mod row seeded by the capacity test takes one.
MY_MENU_CAPACITY = 16
SETUP_SHOW_TABLE_ID = 601
NONE = 0x66
SETUP_VALUE_ENTRY = 6
PAGE_VALUE_ENTRY = 7
OFF, ON = 0, 1


def press_once(camera, key):
    before = menu_state(camera)
    changed = lambda: menu_state(camera) != before
    if key in ('UP', 'DOWN'):
        if camera.word(NODE + 4) == USER_SETTING_TABLE_ID:
            # A short press avoids stock's key repeat here; one can fall between key
            # scans, so press again only while nothing has moved.
            for _ in range(3):
                camera.press(key, hold=4_000_000, after=25_000_000)
                camera.run(500_000_000)
                if changed():
                    break
        else:
            camera.press(key, hold=30_000_000, held_until=changed, until=changed)
    else:
        camera.press(key, hold=11_000_000 if key == 'DISP_B' else 15_000_000,
                     after=150_000_000, until=changed)
    for _ in range(45):
        if changed():
            return
        camera.run(10_000_000)
    raise AssertionError((key, before, menu_state(camera)))


def select_row(camera, table, row):
    for _ in range(40):
        assert camera.word(NODE) == table
        if camera.word(NODE + 8) == row:
            return
        press_once(camera, 'UP' if camera.word(NODE + 8) > row else 'DOWN')
    assert camera.word(NODE + 8) == row


@pytest.fixture(scope='module')
def mod_menu_card(tmp_path_factory):
    from tools import verify_sd_boot_v1_xpp_emulator as verify
    from decomp.tools import mod_ninja_xpp
    from tools.sd_boot import xpp_mods

    root = tmp_path_factory.mktemp('my-menu-mod-card')
    build = mod_ninja_xpp.build(mod_ninja_xpp.Request(
        (ASPECT_MOD, SETUP_MOD, CATALOG_MOD, LISTS_MOD), target=FIRMWARE, region='located-0'))
    manifest = json.loads((build / 'manifest.json').read_text())
    card = root / 'sd-card'
    xpp_mods.compose_card(FIRMWARE, build, card)
    target = json.loads((registry.ROOT / 'decomp/mods/targets/xt20-211.json').read_text())
    facts = json.loads(stock_facts.firmware_file(registry.load(FIRMWARE), 'facts.json').read_text())['facts']
    capacity = target['menu_layout']['capacity']
    return {
        'root': root,
        'ffboot': (card / 'ffboot.bin').read_bytes(),
        'facts': facts,
        'symbols': {name: int(value, 16) for name, value in {**target['symbols'], **manifest['symbols']}.items()},
        'label_count': capacity['entries'] + capacity['value_pool'] + 2 * capacity['pages'],
    }


def start_mod_camera(card, files=None):
    from tools import verify_sd_boot_v1_xpp_emulator as verify

    board, options, result = verify.ready_board(
        FIRMWARE, card['ffboot'], 600_000_000, card_files=files, settle_instructions=400_000_000)
    assert result['failure'] is None and result['rec_reached_at'] is not None, result
    camera = Camera(board, card['facts'], options['xpp_adc']['samples'])
    camera.root = card['root'] / 'screenshots'
    camera.root.mkdir(parents=True, exist_ok=True)
    camera.symbols = card['symbols']
    camera.label_count = card['label_count']
    camera.frame = board.latest_frames.get(0)
    return camera


def word(camera, name):
    return camera.word(camera.symbols[name])


def menu_bytes(camera):
    return bytes(camera.board.read_physical(MENU_BYTES, MENU_BYTES_SIZE))


def settings_banks(camera):
    # bStatusRecMenu is stock's record of the menu state at close (stock setter, also on a
    # stock card); it is not a setting the mod rows may touch, so it is left out.
    banks = []
    for bank in range(SETTINGS_BANK_COUNT):
        data = bytearray(camera.board.read_physical(SETTINGS_BANK + bank * SETTINGS_BANK_SIZE,
                                                    SETTINGS_BANK_SIZE))
        data[STATUS_REC_MENU_OFFSET] = 0
        banks.append(bytes(data))
    return tuple(banks)


def bank_changes(before, after):
    return [(bank, hex(SETTINGS_BANK + bank * SETTINGS_BANK_SIZE + i), b[i], a[i])
            for bank, (b, a) in enumerate(zip(before, after)) for i in range(len(b)) if b[i] != a[i]][:40]


def seg5_irq_table_bytes(camera):
    return bytes(camera.board.read_physical(
        SEG5_IRQ_TABLE, SEG5_IRQ_TABLE_ENTRIES * SEG5_IRQ_TABLE_ENTRY_SIZE))


def irq_table_changes(before, after):
    return [(i, struct.unpack_from('<4I', before, 16 * i), struct.unpack_from('<4I', after, 16 * i))
            for i in range(SEG5_IRQ_TABLE_ENTRIES) if before[16 * i:16 * i + 16] != after[16 * i:16 * i + 16]]


def assert_irq_table_intact(camera, before):
    """The table keeps every entry's flags. Stock drivers register, swap and remove handlers as the
    camera changes state (the card save registers entry 55's handler, 0xc8277c in the graph profile;
    long menu sessions swap entry 51 to another segment 6 handler and clear entry 69), so a handler
    word may change to 0 or to a function entry in segment 5 or 6. A stack overrun would write other
    words or a non-code value."""
    changes = irq_table_changes(before, seg5_irq_table_bytes(camera))
    for _, old, new in changes:
        handler = new[3]
        assert old[:3] == new[:3] and (handler == 0 or (
            any(start <= handler < end for start, end in (SEG5_CODE, SEG6_CODE)) and
            camera.word(handler) & 0xffff0000 == 0xe92d0000)), \
            [(i, [hex(v) for v in b], [hex(v) for v in a]) for i, b, a in changes]


def table_rows(camera, table):
    count = camera.word(NODE + 0x10)
    rows = camera.word(table + 0x10)
    return [camera.word(rows + 8 * i) for i in range(count)]


def label_rows(camera, table):
    count = camera.word(NODE + 0x10)
    resources = camera.word(table + 0x14)
    labels = []
    for row in range(count):
        # Lists keep a row's label in word 1; engine pages in word 2 (stock page layout).
        tagged = camera.word(resources + 48 * row + 4)
        if tagged >> 24 != 0xfe:
            tagged = camera.word(resources + 48 * row + 8)
        if tagged >> 24 != 0xfe:
            labels.append('')
            continue
        index = tagged & 0xffffff
        assert index < camera.label_count
        pointer = camera.symbols['xpp_menu_labels'] + 32 * index
        labels.append(bytes(camera.board.read_physical(pointer, 32)).split(b'\0')[0].decode())
    return labels


def select_label(camera, table, label):
    labels = label_rows(camera, table)
    assert label in labels, (label, labels)
    select_row(camera, table, labels.index(label))
    return labels.index(label)


def select_child_row(camera, table, child):
    rows = camera.word(table + 0x10)
    for row in range(256):
        key = camera.word(rows + 8 * row)
        if key == 0x7ffffffe:
            break
        if camera.word(rows + 8 * row + 4) == child:
            select_row(camera, table, row)
            return row
    raise AssertionError((hex(table), hex(child)))


def open_menu_tab(camera, tab, require_entry=True):
    press_once(camera, 'EXE_M')
    for _ in range(8):
        if camera.word(NODE) == TAB_BAR:
            break
        press_once(camera, 'LEFT')
    assert camera.word(NODE) == TAB_BAR
    select_row(camera, TAB_BAR, tab)
    if require_entry:
        press_once(camera, 'RIGHT')
        return
    # Stock returns to the tab bar when its MY MENU holds no row available in this
    # mode; the caller compares that outcome between cards.
    camera.press('RIGHT', hold=15_000_000, after=150_000_000)
    camera.run(600_000_000)


def my_menu_entry(camera):
    table = camera.word(NODE)
    rows = camera.word(table + 0x10) if table == camera.symbols['my_menu_tab_table'] else None
    return table, camera.word(NODE + 4), rows


def native_menu_press(camera, key):
    if key in ('UP', 'DOWN') and camera.word(NODE + 4) == USER_SETTING_TABLE_ID:
        camera.press(key, hold=4_000_000, after=25_000_000)
        camera.run(500_000_000)
    else:
        camera.press(key, hold=15_000_000, after=25_000_000)
    return menu_state(camera)


def measured_add_press(camera, key):
    camera.press(key, hold=15_000_000, after=25_000_000)
    camera.run(500_000_000)
    return menu_state(camera)


def assert_menu_node(camera, table, key, row):
    state = menu_state(camera)
    assert state[0] == table and state[1] == key and state[2] == row, state


def open_my_menu_setting(camera, verify_return=False):
    symbols = camera.symbols
    open_menu_tab(camera, 5)
    setup = symbols['setup_table']
    assert camera.word(NODE) == setup
    user_setting = symbols['setup_base_table']
    setup_row = select_child_row(camera, setup, user_setting)
    assert camera.word(NODE + 8) == setup_row
    state = native_menu_press(camera, 'EXE_M')
    assert state[0] == user_setting and state[1] == USER_SETTING_TABLE_ID and state[2] == 0, state
    assert_menu_node(camera, user_setting, USER_SETTING_TABLE_ID, 0)
    select_row(camera, user_setting, 4)
    state = menu_state(camera)
    assert state[0] == user_setting and state[1] == USER_SETTING_TABLE_ID and state[2] == 4, state
    assert_menu_node(camera, user_setting, USER_SETTING_TABLE_ID, 4)
    rows = camera.word(user_setting + 0x10)
    assert camera.word(rows + 8 * 4) == MY_MENU_SETTING_KEY
    assert camera.word(rows + 8 * 4 + 4) == symbols['my_menu_setting_table']
    setting = symbols['my_menu_setting_table']
    state = native_menu_press(camera, 'EXE_M')
    assert state[0] == setting and state[1] == MY_MENU_SETTING_TABLE_ID and state[2] == 0, state
    assert_menu_node(camera, setting, MY_MENU_SETTING_TABLE_ID, 0)
    if verify_return:
        camera.run(600_000_000)
        assert_menu_node(camera, setting, MY_MENU_SETTING_TABLE_ID, 0)
        state = native_menu_press(camera, 'DISP_B')
        assert state[0] == user_setting and state[1] == USER_SETTING_TABLE_ID and state[2] == 4, state
        assert_menu_node(camera, user_setting, USER_SETTING_TABLE_ID, 4)
        press_once(camera, 'RIGHT')
        state = menu_state(camera)
        assert state[0] == setting and state[1] == MY_MENU_SETTING_TABLE_ID and state[2] == 0, state
        assert_menu_node(camera, setting, MY_MENU_SETTING_TABLE_ID, 0)


def add_group_table(camera, address, stock):
    """A group list is stock's table, or the mod's copy of it once the group has mod rows:
    the copy keeps stock's header (index, property, parent, id) and only swaps rows/resources."""
    if address == stock:
        return True
    header = lambda base: [camera.word(base + offset) for offset in (0, 4, 0xc, 0x18)]
    return header(address) == header(stock)


def select_add_setup_group(camera):
    symbols = camera.symbols
    setting = symbols['my_menu_setting_table']
    add_table = symbols['my_menu_add_table']
    add_row = select_child_row(camera, setting, add_table)
    assert_menu_node(camera, setting, MY_MENU_SETTING_TABLE_ID, add_row)
    state = measured_add_press(camera, 'EXE_M')
    # Stock reopens ADD ITEMS on the group last used: a later visit lands on SET UP itself.
    if state[1] == MY_MENU_ADD_SETUP_TABLE_ID and add_group_table(camera, state[0], symbols['my_menu_add_setup_table']):
        return state[0]
    assert add_group_table(camera, state[0], symbols['my_menu_add_image_table']) and \
        state[1] == MY_MENU_ADD_IMAGE_TABLE_ID and state[2] == 0, state
    state = measured_add_press(camera, 'UP')
    # UP from the first row continues into the previous group that has a selectable row. Without mod rows
    # stock skips SET UP (it moves to MOVIE's last row); its mod rows are selectable, so with them UP enters
    # SET UP, on SCREEN SET-UP (row 2), stock's last selectable row there.
    if state[1] == MY_MENU_ADD_SETUP_TABLE_ID and add_group_table(camera, state[0], symbols['my_menu_add_setup_table']):
        assert state[2] == 2, state
        return state[0]
    assert add_group_table(camera, state[0], symbols['my_menu_add_movie_table']) and \
        state[1] == MY_MENU_ADD_MOVIE_TABLE_ID and state[2] == 5, state
    state = measured_add_press(camera, 'LEFT')
    assert state[0] == add_table and state[1] == MY_MENU_ADD_TABLE_ID and state[2] == 4, state
    state = measured_add_press(camera, 'DOWN')
    assert state[0] == add_table and state[1] == MY_MENU_ADD_TABLE_ID and state[2] == 5, state
    setup_row = select_child_row(camera, add_table, symbols['my_menu_add_setup_table'])
    assert setup_row == 5
    state = measured_add_press(camera, 'RIGHT')
    assert add_group_table(camera, state[0], symbols['my_menu_add_setup_table']) and \
        state[1] == MY_MENU_ADD_SETUP_TABLE_ID and state[2] == 2, state
    return state[0]


def add_custom_row(camera, table, label):
    row = select_label(camera, table, label)
    banks = settings_banks(camera)
    state = measured_add_press(camera, 'EXE_M')
    insert_table, table_id, last = state[:3]
    assert insert_table != table and table_id == MY_MENU_ADD_LOCATION_TABLE_ID, state
    assert label_rows(camera, insert_table)[last] == label

    if last:
        assert measured_add_press(camera, 'DOWN')[:3] == [insert_table, table_id, 0]
        assert label_rows(camera, insert_table)[0] == label
        assert measured_add_press(camera, 'LEFT')[:3] == [table, MY_MENU_ADD_SETUP_TABLE_ID, row]
        assert settings_banks(camera) == banks, bank_changes(banks, settings_banks(camera))
        assert measured_add_press(camera, 'EXE_M')[:3] == [insert_table, table_id, last]

    assert measured_add_press(camera, 'EXE_M')[:3] == [table, MY_MENU_ADD_SETUP_TABLE_ID, row]
    assert settings_banks(camera) == banks, bank_changes(banks, settings_banks(camera))
    return row


def add_stock_setup_row(camera, table, row, initial_bytes):
    rows = camera.word(table + 0x10)
    setup_show = camera.word(rows + 8 * 2 + 4)
    assert setup_show != 0
    state = measured_add_press(camera, 'EXE_M')
    assert state[0] == setup_show and state[1] == SETUP_SHOW_TABLE_ID and state[2] == 6, state
    stock_keys = table_rows(camera, setup_show)
    assert row < len(stock_keys) and stock_keys[row] not in initial_bytes[1:] and \
        stock_keys[row] not in (0, NONE), (stock_keys, initial_bytes)
    select_row(camera, setup_show, row)
    state = measured_add_press(camera, 'EXE_M')
    assert state[0] == camera.symbols['my_menu_rank_table'] and \
        state[1] == MY_MENU_ADD_LOCATION_TABLE_ID and state[2] == 0, state
    state = measured_add_press(camera, 'EXE_M')
    assert state[0] == setup_show and state[1] == SETUP_SHOW_TABLE_ID and state[2] == row, state
    for _ in range(30):
        if menu_bytes(camera) != initial_bytes:
            break
        camera.run(50_000_000)
    if menu_bytes(camera) == initial_bytes:
        leave_menu(camera)
        for _ in range(30):
            if menu_bytes(camera) != initial_bytes:
                break
            camera.run(50_000_000)
    assert menu_bytes(camera) != initial_bytes, menu_state(camera)
    leave_menu(camera)
    return menu_bytes(camera)


ADD_GROUPS = (
    ('my_menu_add_image_table', 508),
    ('my_menu_add_focus_table', 509),
    ('my_menu_add_rec_table', 510),
    ('my_menu_add_flash_table', 511),
    ('my_menu_add_movie_table', 512),
    ('my_menu_add_setup_table', 513),
)


def add_selectable_rows(camera, count, skip_child_rows=False):
    """Add the open stock list's selectable rows, up to `count`; return how many were added.

    The node's row states (bytes from +32) mark greyed rows nonzero. Item rows carry their option
    table as child; in SET UP a child row opens a submenu instead, so `skip_child_rows` leaves those out. Row keys and the stored
    slot bytes are different encodings: an empty slot stores 0x49, which is also one row's key,
    so such a row cannot be told apart in the bytes and is left out."""
    table = camera.word(NODE)
    keys = table_rows(camera, table)
    states = bytes(camera.board.read_physical(NODE + 32, len(keys)))
    added = 0
    for row, key in enumerate(keys):
        if added == count:
            break
        initial_bytes = menu_bytes(camera)
        # Keys above 0xff are mod rows, which are not stock items.
        if states[row] or key in (0, NONE) or key > 0xff or key in initial_bytes[1:] or skip_child_rows and \
                camera.word(camera.word(table + 0x10) + 8 * row + 4):
            continue
        select_row(camera, table, row)
        state = measured_add_press(camera, 'EXE_M')
        # Stock's location step starts after the last stored item.
        used = sum(byte != MY_MENU_EMPTY_SLOT for byte in initial_bytes[1:])
        assert state[0] == camera.symbols['my_menu_rank_table'] and \
            state[1] == MY_MENU_ADD_LOCATION_TABLE_ID and state[2] == used, (row, state, used)
        state = measured_add_press(camera, 'EXE_M')
        if used + 2 == MY_MENU_CAPACITY:
            # The last free slot: stock returns to the ADD ITEMS rail instead of the list.
            assert state[1] == MY_MENU_ADD_TABLE_ID, (row, state)
        else:
            assert state[0] == table and state[2] == row, (row, state)
        for _ in range(30):
            if menu_bytes(camera) != initial_bytes:
                break
            camera.run(50_000_000)
        assert menu_bytes(camera) != initial_bytes, (row, menu_state(camera))
        added += 1
    return added


def open_add_group(camera, name, table_id):
    """From outside the menu: MY MENU SETTING > ADD ITEMS > the group `name`."""
    open_my_menu_setting(camera)
    setting = camera.symbols['my_menu_setting_table']
    add_table = camera.symbols['my_menu_add_table']
    select_child_row(camera, setting, add_table)
    press_once(camera, 'RIGHT')
    # Stock reopens ADD ITEMS on the group list used last; LEFT moves to the group rail.
    if menu_state(camera)[1] != MY_MENU_ADD_TABLE_ID:
        press_once(camera, 'LEFT')
    select_child_row(camera, add_table, camera.symbols[name])
    press_once(camera, 'RIGHT')
    state = menu_state(camera)
    assert state[1] == table_id, (name, state)
    return state[0]


def add_stock_rows(camera, count):
    """Fill `count` stock slots through stock's Add flow, group by group. In REC most SET UP
    rows are greyed, so the other groups supply most items; SET UP adds its display list."""
    added = 0
    for name, table_id in ADD_GROUPS:
        group = open_add_group(camera, name, table_id)
        added += add_selectable_rows(camera, count - added, skip_child_rows=name == 'my_menu_add_setup_table')
        if added < count and name == 'my_menu_add_setup_table':
            rows = camera.word(group + 0x10)
            for row in range(len(table_rows(camera, group))):
                child = camera.word(rows + 8 * row + 4)
                if not child or added == count:
                    continue
                select_row(camera, group, row)
                if measured_add_press(camera, 'EXE_M')[0] == child:
                    added += add_selectable_rows(camera, count - added)
        leave_menu(camera)
        if added == count:
            break
    assert added == count, ('selectable stock items ran out', added, count)
    return menu_bytes(camera)


def open_add_setup(camera):
    # Selecting an item may return to either the category list or MY MENU SETTING.
    # Reopen through the native path so each subsequent choice starts at a known screen.
    if camera.word(NODE + 4) != MY_MENU_ADD_SETUP_TABLE_ID:
        leave_menu(camera)
        open_my_menu_setting(camera)
        select_add_setup_group(camera)
    assert camera.word(NODE + 4) == MY_MENU_ADD_SETUP_TABLE_ID


def read_settings_file(camera, expected_items):
    from fujimod._native.emulator import NativeError

    for _ in range(8):
        camera.run(100_000_000)
        try:
            saved = bytes(camera.board.native.card_read('sd', 'FUJIMOD/SETTINGS.JSN'))
        except NativeError:
            continue
        document = json.loads(saved)
        if document.get('my_menu', {}).get('items') == expected_items:
            return document
    raise AssertionError('FUJIMOD/SETTINGS.JSN did not save the MY MENU section')


@pytest.mark.timeout(3600, method='thread')
def test_add_rank_remove_page_rows_and_restart(mod_menu_card):
    from decomp.mods.lib.menu.xpp.tests.test_setup_list import setup_option_table

    camera = start_mod_camera(mod_menu_card)
    try:
        initial_stock_bytes = menu_bytes(camera)
        open_my_menu_setting(camera, verify_return=True)
        stock_irq_table = seg5_irq_table_bytes(camera)
        symbols = camera.symbols
        add_setup = select_add_setup_group(camera)
        assert camera.word(NODE) == add_setup and camera.word(NODE + 4) == MY_MENU_ADD_SETUP_TABLE_ID

        candidate_labels = label_rows(camera, add_setup)
        assert 'LIST SETUP' in candidate_labels
        assert 'LIST PAGE' in candidate_labels
        camera.run(300_000_000)
        camera.save(camera.root / 'my-menu-add-items.png')

        # The stock selector starts empty in the graph profile. Add one native
        # SETUP item first; the later mod-only operations must preserve its bytes.
        stock_only_bytes = add_stock_setup_row(camera, add_setup, 6, initial_stock_bytes)
        stock_only_banks = settings_banks(camera)
        assert stock_only_bytes != initial_stock_bytes

        open_add_setup(camera)
        add_setup = camera.word(NODE)
        add_custom_row(camera, add_setup, 'LIST SETUP')
        assert_irq_table_intact(camera, stock_irq_table)
        after_first_mod = menu_bytes(camera)
        assert after_first_mod == stock_only_bytes
        open_add_setup(camera)
        add_setup = camera.word(NODE)
        add_custom_row(camera, add_setup, 'LIST PAGE')
        assert_irq_table_intact(camera, stock_irq_table)
        assert menu_bytes(camera) == stock_only_bytes
        stock_only_banks = settings_banks(camera)

        leave_menu(camera)
        open_menu_tab(camera, MY_MENU_TAB)
        my_menu_table = camera.word(NODE)
        assert my_menu_table == symbols['xpp_menu_my_menu_table']
        labels = label_rows(camera, my_menu_table)
        assert 'LIST SETUP' in labels and 'LIST PAGE' in labels
        assert len(labels) == 3
        # Stock rows keep their native key, so stock's own availability checks still apply.
        stock_keys = set(table_rows(camera, symbols['my_menu_tab_table'])) - {NONE}
        assert sum(key in stock_keys for key in table_rows(camera, my_menu_table)) == 1, \
            (stock_keys, table_rows(camera, my_menu_table))
        camera.run(300_000_000)
        camera.save(camera.root / 'my-menu-mixed-items.png')

        setup_row = labels.index('LIST SETUP')
        select_row(camera, my_menu_table, setup_row)
        press_once(camera, 'RIGHT')
        assert camera.word(NODE) == setup_option_table(camera, SETUP_VALUE_ENTRY)
        assert cursor_value(camera) == OFF
        camera.press('DOWN', hold=9_000_000, after=150_000_000)
        assert word(camera, 'lists_test_setup') == ON
        assert settings_banks(camera) == stock_only_banks, bank_changes(stock_only_banks, settings_banks(camera))
        press_once(camera, 'EXE_M')
        assert camera.word(NODE) == my_menu_table
        assert word(camera, 'lists_test_setup') == ON

        labels = label_rows(camera, my_menu_table)
        page_row = labels.index('LIST PAGE')
        select_row(camera, my_menu_table, page_row)
        press_once(camera, 'RIGHT')
        page_table = camera.word(NODE)
        assert camera.word(NODE + 0x10) == 1
        assert label_rows(camera, page_table) == ['PAGE ROW']
        press_once(camera, 'RIGHT')
        assert camera.word(NODE) == setup_option_table(camera, PAGE_VALUE_ENTRY)
        assert cursor_value(camera) == OFF
        camera.press('DOWN', hold=9_000_000, after=150_000_000)
        assert word(camera, 'lists_test_page') == ON
        assert settings_banks(camera) == stock_only_banks, bank_changes(stock_only_banks, settings_banks(camera))
        press_once(camera, 'EXE_M')
        assert camera.word(NODE) == page_table
        assert word(camera, 'lists_test_page') == ON
        press_once(camera, 'DISP_B')
        assert camera.word(NODE) == my_menu_table

        # Rank the custom row above the stock slot; the native selector bytes
        # must remain the stock-only result throughout custom ordering.
        leave_menu(camera)
        open_my_menu_setting(camera)
        setting = symbols['my_menu_setting_table']
        select_child_row(camera, setting, symbols['my_menu_rank_table'])
        press_once(camera, 'RIGHT')
        rank_table = camera.word(NODE)
        assert rank_table != symbols['my_menu_rank_table']
        assert camera.word(rank_table + 0x10) != symbols['my_menu_rank_rows']
        rank_labels = label_rows(camera, rank_table)
        assert rank_labels.count('LIST SETUP') == 1
        rank_setup = rank_labels.index('LIST SETUP')
        select_row(camera, rank_table, rank_setup)
        press_once(camera, 'UP')
        assert menu_bytes(camera) == stock_only_bytes
        assert settings_banks(camera) == stock_only_banks, bank_changes(stock_only_banks, settings_banks(camera))
        rank_labels = label_rows(camera, rank_table)
        assert rank_labels[0] == 'LIST SETUP'
        assert table_rows(camera, rank_table)[1] == camera.word(symbols['my_menu_rank_rows'])

        # Delete the remaining page registration through REMOVE ITEMS.
        leave_menu(camera)
        open_my_menu_setting(camera)
        setting = symbols['my_menu_setting_table']
        select_child_row(camera, setting, symbols['my_menu_remove_table'])
        press_once(camera, 'RIGHT')
        remove_table = camera.word(NODE)
        remove_labels = label_rows(camera, remove_table)
        assert 'LIST PAGE' in remove_labels
        select_row(camera, remove_table, remove_labels.index('LIST PAGE'))
        camera.press('EXE_M', hold=9_000_000, after=150_000_000)
        assert menu_bytes(camera) == stock_only_bytes
        assert settings_banks(camera) == stock_only_banks, bank_changes(stock_only_banks, settings_banks(camera))
        leave_menu(camera)

        expected_items = [{'name': 'lists_test_setup_item', 'position': 0}]
        document = read_settings_file(camera, expected_items)
        assert document['my_menu']['items'] == expected_items
        document['my_menu']['items'].append({'name': 'removed_from_this_build', 'position': 1})
        restart_settings = json.dumps(document, separators=(',', ':')).encode('ascii')
        camera.board.close()
        camera = None
        camera = start_mod_camera(mod_menu_card, {'FUJIMOD/SETTINGS.JSN': restart_settings})
        open_menu_tab(camera, MY_MENU_TAB)
        persisted_table = camera.word(NODE)
        assert persisted_table == camera.symbols['xpp_menu_my_menu_table']
        persisted_labels = label_rows(camera, persisted_table)
        assert persisted_labels == ['LIST SETUP']
    finally:
        if camera is not None:
            camera.board.close()


@pytest.mark.timeout(3600, method='thread')
def test_my_menu_full_capacity(mod_menu_card):
    """One saved mod row and fifteen stock items fill MY MENU: stock's Add candidates and the mod rows
    stop accepting OK, nothing in the stock bytes changes, and MY MENU shows all sixteen rows."""
    saved = json.dumps({'my_menu': {'items': [{'name': 'lists_test_setup_item', 'position': 0}]}})
    camera = start_mod_camera(mod_menu_card, {'FUJIMOD/SETTINGS.JSN': saved.encode('ascii')})
    try:
        stock_irq_table = seg5_irq_table_bytes(camera)
        # The mod row comes from the card; the stock slots start empty.
        assert all(byte == MY_MENU_EMPTY_SLOT for byte in menu_bytes(camera)[1:]), menu_bytes(camera).hex()
        # Fill the remaining fifteen stock slots through the native Add flow.
        before_full = menu_bytes(camera)
        full_bytes = add_stock_rows(camera, 15)
        assert full_bytes != before_full, full_bytes.hex()

        # The native parent still opens at capacity, but Add candidates cannot
        # be selected and no stock selector bytes change after attempted input.
        open_my_menu_setting(camera)
        setting = camera.symbols['my_menu_setting_table']
        select_child_row(camera, setting, camera.symbols['my_menu_add_table'])
        press_once(camera, 'RIGHT')
        # Stock opens ADD ITEMS on a group list; LEFT moves to the group rail.
        if menu_state(camera)[1] != MY_MENU_ADD_TABLE_ID:
            press_once(camera, 'LEFT')
        state = menu_state(camera)
        assert state[0] == camera.symbols['my_menu_add_table'] and \
            state[1] == MY_MENU_ADD_TABLE_ID, state
        for name, table_id in ADD_GROUPS:
            parent = camera.symbols['my_menu_add_table']
            select_child_row(camera, parent, camera.symbols[name])
            # At capacity stock refuses to open a group whose rows can no longer be added
            # (every group except SET UP in REC); RIGHT and OK leave the rail and the bytes.
            on_rail = menu_state(camera)
            state = measured_add_press(camera, 'RIGHT')
            if state == on_rail:
                assert measured_add_press(camera, 'EXE_M') == on_rail, name
                assert menu_bytes(camera) == full_bytes, name
                continue
            # SET UP still opens on its first row that leads to a child list. Walk the
            # reachable rows: OK may only open a row's own child list, never add it.
            assert state[1] == table_id, (name, state)
            add_group = state[0]
            keys = table_rows(camera, add_group)
            group_rows = camera.word(add_group + 0x10)
            visited = []
            while state[0] == add_group and state[2] not in visited:
                row = state[2]
                visited.append(row)
                child = camera.word(group_rows + 8 * row + 4)
                after = measured_add_press(camera, 'EXE_M')
                if after != state:
                    assert child and after[0] == child, (name, row, state, after)
                    assert measured_add_press(camera, 'LEFT') == state, (name, row)
                assert menu_bytes(camera) == full_bytes, (name, row)
                state = measured_add_press(camera, 'DOWN')
            # Stock greys every addable row, mod rows included; only child-list rows stay reachable.
            assert visited and all(camera.word(group_rows + 8 * row + 4) for row in visited), (name, visited, keys)
            assert not any(keys[row] > 0xff for row in visited), (name, visited, keys)
            if menu_state(camera)[0] == add_group:
                press_once(camera, 'LEFT')
            state = menu_state(camera)
            assert state[0] == parent, (name, state)

        leave_menu(camera)
        open_menu_tab(camera, MY_MENU_TAB)
        full_table = camera.word(NODE)
        full_labels = label_rows(camera, full_table)
        assert full_table == camera.symbols['xpp_menu_my_menu_table']
        assert len(full_labels) == 16 and 'LIST SETUP' in full_labels, full_labels
        assert_irq_table_intact(camera, stock_irq_table)
        camera.run(300_000_000)
        camera.save(camera.root / 'my-menu-full-capacity.png')
    finally:
        camera.board.close()


def marked_rail_row(camera, path):
    from PIL import Image

    camera.save(path)
    image = Image.open(path).convert('RGB')
    marked = [y for y in range(image.size[1]) if image.getpixel((RAIL_COLUMN, y))[0] > 150]
    assert marked, path
    return round((min(marked) - RAIL_TOP) / RAIL_ROW_HEIGHT)


@pytest.mark.timeout(1800, method='thread')
def test_add_items_rail_marks_each_open_group(mod_menu_card):
    """Groups with mod rows open as the mod's copies of stock's lists; the rail must still mark the
    group's own row on screen (stock marked I.Q. for every copy: the rail reads a row stock leaves at 0)."""
    camera = start_mod_camera(mod_menu_card)
    try:
        symbols = camera.symbols
        open_my_menu_setting(camera)
        setting = symbols['my_menu_setting_table']
        rail = symbols['my_menu_add_table']
        select_child_row(camera, setting, rail)
        state = measured_add_press(camera, 'EXE_M')
        assert state[1] == MY_MENU_ADD_IMAGE_TABLE_ID, state
        state = measured_add_press(camera, 'LEFT')
        assert state[0] == rail and state[1] == MY_MENU_ADD_TABLE_ID, state
        copies = []
        for name, table_id in ADD_GROUPS:
            row = select_child_row(camera, rail, symbols[name])
            state = measured_add_press(camera, 'RIGHT')
            assert state[1] == table_id and add_group_table(camera, state[0], symbols[name]), (name, state)
            if state[0] != symbols[name]:
                copies.append(name)
            # The screen trails the menu state; let it catch up before reading the rail.
            camera.run(700_000_000)
            assert marked_rail_row(camera, camera.root / f'my-menu-rail-{name}.png') == row, name
            state = measured_add_press(camera, 'LEFT')
            assert state[0] == rail and state[2] == row, (name, state)
        assert copies, 'no ADD ITEMS group was a mod copy'
    finally:
        camera.board.close()


def tab_row_text_pixels(image, row):
    """Pixels in a MY MENU row's label and value area that stand out from the row's background."""
    top = TAB_ROW_TOP + TAB_ROW_HEIGHT * row
    pixels = [sum(image.getpixel((x, y))) for y in range(top + 6, top + 38) for x in range(130, 700, 2)]
    background = sorted(pixels)[len(pixels) // 2]
    return sum(abs(value - background) > 120 for value in pixels)


@pytest.mark.timeout(1800, method='thread')
def saved_my_menu_items(camera):
    from fujimod._native.emulator import NativeError

    camera.run(800_000_000)
    try:
        saved = bytes(camera.board.native.card_read('sd', 'FUJIMOD/SETTINGS.JSN'))
    except NativeError:
        return []
    return json.loads(saved).get('my_menu', {}).get('items', [])


def test_add_items_cursor_moves_add_nothing(mod_menu_card):
    """Stock applies the row under the cursor to SELECT_FIRST on every cursor move in an add list, not only
    on OK. Moving the cursor across mod rows adds nothing; OK adds the row under the cursor, and only it.
    (On the camera every mod row the cursor passed was added, and OK then did nothing.)"""
    camera = start_mod_camera(mod_menu_card)
    try:
        open_my_menu_setting(camera)
        add_setup = select_add_setup_group(camera)
        labels = label_rows(camera, add_setup)
        setup_row, page_row = labels.index('LIST SETUP'), labels.index('LIST PAGE')
        # Land on both mod rows and move past them in both directions.
        for row in (max(setup_row, page_row), min(setup_row, page_row), max(setup_row, page_row)):
            select_row(camera, add_setup, row)
            camera.run(200_000_000)
        leave_menu(camera)
        assert saved_my_menu_items(camera) == []

        open_my_menu_setting(camera)
        add_setup = select_add_setup_group(camera)
        add_custom_row(camera, add_setup, 'LIST SETUP')
        leave_menu(camera)
        expected = [{'name': 'lists_test_setup_item', 'position': 0}]
        assert read_settings_file(camera, expected)['my_menu']['items'] == expected
    finally:
        camera.board.close()


def test_my_menu_tab_draws_stock_and_mod_rows(mod_menu_card):
    """The MY MENU tab with a stock item and a mod row: both rows are counted and drawn, and the highlight is on
    the cursor's row (stock counts and draws the tab from the table it resolves by key, which held an empty slot)."""
    from PIL import Image

    camera = start_mod_camera(mod_menu_card)
    try:
        initial = menu_bytes(camera)
        open_my_menu_setting(camera)
        add_setup = select_add_setup_group(camera)
        add_stock_setup_row(camera, add_setup, 6, initial)
        open_add_setup(camera)
        add_custom_row(camera, camera.word(NODE), 'LIST SETUP')
        leave_menu(camera)
        open_menu_tab(camera, MY_MENU_TAB)
        table = camera.word(NODE)
        assert table == camera.symbols['xpp_menu_my_menu_table']
        assert camera.word(NODE + 16) == 2, menu_state(camera)
        # The stock item is greyed in REC, so the cursor starts on the mod row and cannot move to the stock one.
        assert camera.word(NODE + 8) == 1, menu_state(camera)
        camera.run(1_500_000_000)
        path = camera.root / 'my-menu-tab.png'
        camera.save(path)
        image = Image.open(path).convert('RGB')
        for drawn in (0, 1):
            assert tab_row_text_pixels(image, drawn) > 100, (path, drawn)
        highlighted = [r for r in range(8) if sum(image.getpixel((
            400, TAB_ROW_TOP + TAB_ROW_HEIGHT * r + 22))) > 450]
        assert highlighted == [1], (path, highlighted)
    finally:
        camera.board.close()


def cursor_value(camera):
    return camera.word(NODE + 8)


@pytest.mark.timeout(900, method='thread')
def test_no_card_stock_my_menu_uses_native_tables_and_keeps_settings(tmp_path, mod_menu_card):
    from tools import verify_sd_boot_v1_xpp_emulator as verify
    from tools.sd_boot.xpp_audit_run import stock_card

    # With the mod image present but no saved mod rows, MY MENU must use the
    # same native table and stock bytes as the stock-only profile.
    mod_camera = start_mod_camera(mod_menu_card)
    try:
        mod_initial = menu_bytes(mod_camera)
        open_my_menu_setting(mod_camera)
        mod_add_setup = select_add_setup_group(mod_camera)
        mod_stock_bytes = add_stock_setup_row(mod_camera, mod_add_setup, 6, mod_initial)
        mod_stock_banks = settings_banks(mod_camera)
        open_menu_tab(mod_camera, MY_MENU_TAB, require_entry=False)
        mod_entry = my_menu_entry(mod_camera)
        assert mod_entry[0] in (TAB_BAR, mod_camera.symbols['my_menu_tab_table']), mod_entry
        assert mod_entry[2] in (None, mod_camera.symbols['my_menu_tab_rows']), mod_entry
        leave_menu(mod_camera)
        mod_medium = mod_camera.board.native.card_medium('sd')
        mod_camera.board.native.card_insert('sd', mod_medium, False, False)
        open_menu_tab(mod_camera, MY_MENU_TAB, require_entry=False)
        mod_entry_no_card = my_menu_entry(mod_camera)
        assert mod_entry_no_card == mod_entry
        assert menu_bytes(mod_camera) == mod_stock_bytes
        # Stock records its own menu position in the banks; the stock card below must
        # show exactly the same changes for the same key sequence.
        mod_camera.run(300_000_000)
        mod_bank_changes = bank_changes(mod_stock_banks, settings_banks(mod_camera))
        assert not json.loads(mod_camera.board.native.card_state('sd'))['present']
    finally:
        mod_camera.board.close()

    subject = stock_card(FIRMWARE)
    board, options, result = verify.ready_board(FIRMWARE, subject.ffboot, 600_000_000)
    assert result['failure'] is None and result['rec_reached_at'] is not None, result
    facts = json.loads(stock_facts.firmware_file(registry.load(FIRMWARE), 'facts.json').read_text())['facts']
    camera = Camera(board, facts, options['xpp_adc']['samples'])
    camera.root = tmp_path / 'screenshots'
    camera.root.mkdir(parents=True, exist_ok=True)
    camera.run(400_000_000)
    target = json.loads((registry.ROOT / 'decomp/mods/targets/xt20-211.json').read_text())
    symbols = {name: int(value, 16) for name, value in target['symbols'].items()}
    camera.symbols = symbols
    camera.label_count = target['menu_layout']['capacity']['entries'] + \
        target['menu_layout']['capacity']['value_pool'] + 2 * target['menu_layout']['capacity']['pages']
    initial = menu_bytes(camera)
    open_my_menu_setting(camera)
    add_setup = select_add_setup_group(camera)
    stock_only_bytes = add_stock_setup_row(camera, add_setup, 6, initial)
    before = settings_banks(camera)
    assert stock_only_bytes == mod_stock_bytes
    assert before == mod_stock_banks
    try:
        open_menu_tab(camera, MY_MENU_TAB, require_entry=False)
        assert my_menu_entry(camera) == mod_entry
        leave_menu(camera)
        medium = board.native.card_medium('sd')
        board.native.card_insert('sd', medium, False, False)
        open_menu_tab(camera, MY_MENU_TAB, require_entry=False)
        assert my_menu_entry(camera) == mod_entry_no_card
        assert menu_bytes(camera) == stock_only_bytes
        camera.run(300_000_000)
        camera.save(camera.root / 'my-menu-stock-no-card.png')
        after = settings_banks(camera)
        assert bank_changes(before, after) == mod_bank_changes
        assert menu_bytes(camera) == stock_only_bytes
        assert not json.loads(board.native.card_state('sd'))['present']
    finally:
        board.close()








