"""Full Recipes through native X-T20 menus on one seeded SD card boot."""
import json

import pytest

from decomp.tools import mod_ninja_xpp
from fujimod._native.emulator import NativeError
from tools import firmware_registry as registry
from tools.sd_boot import xpp_mods

from decomp.mods.lib.menu.xpp.tests.xt20_menu import NODE, SETUP_LIST, SETUP_TAB, cursor, leave_menu, menu_state, open_func_list, step  # noqa: E402
from decomp.mods.lib.menu.xpp.tests.xt20_menu import open_quick_screen, turn  # noqa: E402
from decomp.mods.lib.menu.xpp.tests.xt20_camera import Camera, FIRMWARE, available, boot_seeded  # noqa: E402
from tools import stock_facts

BUILD = mod_ninja_xpp.Request(('recipes', 'menu-order', 'halation'), target=FIRMWARE, region='located-0')
pytestmark = [
    pytest.mark.skipif(available() is not None, reason='needs xt20-211 and Arm GNU 13.2.Rel1'),
    pytest.mark.timeout(1800, method='thread'),
    pytest.mark.ninja_build(BUILD),
]

ROW_END = 0x7ffffffe
MENU_TEXT_MAGIC = 0x54787058
RX_READY = 1
STRONG_RED = (3, 2)
OFF_WARM = (0, 0)
FAVORITES = (
    ('A.JSN', 'Calm Light', 'strong', 'red', STRONG_RED),
    ('C2.JSN', 'Soft Amber', 'strong', 'warm', (3, 0)),
    ('C3.JSN', 'Red Mist', 'weak', 'red', (1, 2)),
    ('C4.JSN', 'Silver Light', 'medium', 'neutral', (2, 1)),
    ('C5.JSN', 'Red Glow', 'ultra', 'red', (4, 2)),
    ('C6.JSN', 'Warm Glow', 'medium', 'warm', (2, 0)),
    ('C7.JSN', 'Silver Mist', 'weak', 'neutral', (1, 1)),
)
# The stored FUNC conversion row at 0xe73838 uses key 0x19 for the
# native Fn handler's SELECT CUSTOM SETTING branch (I.Q. item 0x60).
FN_CUSTOM_SETTING_KEY = 0x19
SELECT_CUSTOM_SETTING_ITEM = 0x60
SELECT_CUSTOM_SETTING_PROPERTY = 0x26
# The native morecore break and arena bounds are byte-verified.
# Uncommitted bytes are a lower bound
# because this count omits free chunks already held by dlmalloc.
HEAP_BREAK = 0xF83410
HEAP_START = 0x1203D88
HEAP_END = 0x1383D88


def heap_headroom(camera):
    heap_break = camera.word(HEAP_BREAK)
    assert HEAP_START <= heap_break <= HEAP_END
    return HEAP_END - heap_break


def recipe_file(name, dynamic_range, **effects):
    return json.dumps(dict(name=name, film_simulation='Provia', dynamic_range=dynamic_range, **effects)).encode()


def word(camera, symbol):
    return camera.word(camera.symbols[symbol])


def status_text(camera):
    return read_text(camera, camera.symbols['rx_status_text'], 36)


def read_text(camera, address, length):
    return bytes(camera.board.read_physical(address, length)).split(b'\0', 1)[0].decode()


def wait_for(camera, condition, message, attempts=40):
    for _ in range(attempts):
        if condition():
            return
        camera.run(100_000_000)
    assert condition(), message


def table_rows(camera, table):
    rows = camera.word(table + 0x10)
    for index in range(256):
        key, child = camera.word(rows + 8 * index), camera.word(rows + 8 * index + 4)
        if key == ROW_END:
            assert child == 0
            return
        yield key, child
    raise AssertionError('unterminated menu table')


def label(camera, table, row, resource_word):
    resource = camera.word(camera.word(table + 0x14) + row * 48 + resource_word * 4)
    if resource >> 24 == 0xfe:
        return read_text(camera, camera.symbols['xpp_menu_labels'] + (resource & 0xffffff) * 32, 32)
    if 0xffff < resource < 0xfe000000 and camera.word(resource) == MENU_TEXT_MAGIC:
        return read_text(camera, camera.word(resource + 4), 64)
    return ''


def labels(camera, table):
    # Lists keep a row's label in word 1; lib/menu's engine pages (FILM EFFECT, HALATION) in word 2.
    return [label(camera, table, row, 1) or label(camera, table, row, 2)
            for row, _ in enumerate(table_rows(camera, table))]


def page_title(camera, table):
    return label(camera, table, 0, 0)


def select_row(camera, table, row):
    for _ in range(len(list(table_rows(camera, table)))):
        assert camera.word(NODE) == table
        if cursor(camera) == row:
            return
        before = menu_state(camera)

        def moved():
            return menu_state(camera) != before

        # Wait for the native event, then release before the key can repeat.
        camera.press('UP' if cursor(camera) > row else 'DOWN',
                     hold=30_000_000, held_until=moved, until=moved)
        assert moved()
    assert camera.word(NODE) == table and cursor(camera) == row


def select_label(camera, table, wanted):
    names = labels(camera, table)
    rows = [i for i, name in enumerate(names) if name.removesuffix(' *') == wanted]
    assert len(rows) == 1, (wanted, names)
    select_row(camera, table, rows[0])


def open_iq(camera):
    step(camera, 'EXE_M')
    iq = camera.symbols['recmenu_image_table']
    assert camera.word(NODE) == iq
    return iq


def open_management(camera):
    iq = open_iq(camera)
    stock_edit = camera.symbols['recmenu_edit_custom_table']
    edit_row, = [i for i, (_, child) in enumerate(table_rows(camera, iq)) if child == stock_edit]
    select_row(camera, iq, edit_row)
    step(camera, 'RIGHT')
    table = camera.word(NODE)
    assert page_title(camera, table) == 'EDIT/SAVE CUSTOM SETTING'
    camera.run(100_000_000)
    camera.save(camera.root / 'edit-save-custom-setting.png')
    return table


def load_recipe(camera, name, expected_names=None):
    wait_for(camera, lambda: not word(camera, 'FM_cardioActive'), 'SD card stayed busy')
    iq = open_iq(camera)
    select_label(camera, iq, 'LOAD RECIPE')
    step(camera, 'RIGHT')
    chooser = camera.word(NODE)
    assert page_title(camera, chooser) == 'LOAD RECIPE'
    if expected_names is not None:
        assert set(labels(camera, chooser)) == expected_names
    select_label(camera, chooser, name)
    step(camera, 'EXE_M')
    assert not camera.word(NODE + 0x850) & 0xff, 'loading a recipe should return to shooting'


def set_halation_control(camera, value):
    table = open_management(camera)
    select_label(camera, table, 'SETTING CONTROL')
    step(camera, 'RIGHT')
    control = camera.word(NODE)
    assert page_title(camera, control) == 'SETTING CONTROL'
    camera.run(100_000_000)
    camera.save(camera.root / 'setting-control.png')
    select_label(camera, control, 'HALATION')
    step(camera, 'RIGHT')
    choices = camera.word(NODE)
    assert page_title(camera, choices) == 'HALATION'
    assert labels(camera, choices) == ['FROM CUSTOM SETTING', 'GLOBAL']
    select_label(camera, choices, value)
    step(camera, 'EXE_M')
    assert camera.word(NODE) == control
    leave_menu(camera)


def halation(camera):
    return word(camera, 'halation_strength'), word(camera, 'halation_color')


def catalog_entry(camera, index):
    assert 0 <= index < word(camera, 'rx_count'), index
    layout = camera.symbols['rx_layout']
    address = camera.symbols['rx_recipes'] + index * camera.word(layout)
    return read_text(camera, address, 13), read_text(camera, address + camera.word(layout + 4), 64)


def open_dynamic_range(camera):
    iq = open_iq(camera)
    dynamic_range = camera.symbols['recmenu_drange_table']
    dr_row, = [i for i, (_, child) in enumerate(table_rows(camera, iq)) if child == dynamic_range]
    select_row(camera, iq, dr_row)
    step(camera, 'RIGHT')
    assert camera.word(NODE) == dynamic_range
    return dynamic_range


def assert_dynamic_range(camera, expected_key):
    dynamic_range = open_dynamic_range(camera)
    assert list(table_rows(camera, dynamic_range))[cursor(camera)][0] == expected_key
    leave_menu(camera)


def select_slot_row(camera, table, slot):
    row, = [i for i, (key, _) in enumerate(table_rows(camera, table)) if key == slot]
    select_row(camera, table, row)


def open_custom_slot_picker(camera):
    wait_for(camera, lambda: not word(camera, 'FM_cardioActive'), 'SD card stayed busy before recall')
    iq = open_iq(camera)
    stock_select = camera.symbols['recmenu_select_custom_table']
    select, = [i for i, (_, child) in enumerate(table_rows(camera, iq)) if child == stock_select]
    select_row(camera, iq, select)
    step(camera, 'RIGHT')
    assert camera.word(NODE) == stock_select
    return stock_select


def recall_iq(camera, slot):
    select_slot_row(camera, open_custom_slot_picker(camera), slot)
    step(camera, 'EXE_M')
    leave_menu(camera)


def assert_recipe_recalled(camera, slot):
    filename, name, _, _, expected_halation = FAVORITES[slot]
    wait_for(camera, lambda: word(camera, 'rx_active') == slot, f'custom setting C{slot + 1} was not recalled')
    assert catalog_entry(camera, word(camera, 'rx_loaded')) == (filename, name)
    assert halation(camera) == expected_halation


def pin_current_to_c7(camera):
    management = open_management(camera)
    select_label(camera, management, 'CURRENT')
    step(camera, 'RIGHT')
    recipe = camera.word(NODE)
    select_label(camera, recipe, 'PIN TO')
    step(camera, 'RIGHT')
    pins = camera.word(NODE)
    assert page_title(camera, pins) == 'PIN TO'
    select_label(camera, pins, 'C7')
    step(camera, 'EXE_M')
    question = camera.word(NODE)
    assert page_title(camera, question) == 'REPLACE C7?'
    select_label(camera, question, 'REPLACE')
    step(camera, 'EXE_M')
    leave_menu(camera)

    def pin_saved():
        if word(camera, 'FM_cardioActive'):
            return False
        try:
            document = json.loads(bytes(camera.board.native.card_read('sd', 'FUJIMOD/SETTINGS.JSN')))
        except NativeError:
            return False
        return document['recipes']['c7'] == FAVORITES[6][0]

    wait_for(camera, pin_saved, 'C7 still points at the missing file')


def recall_fn(camera, slot):
    open_func_list(camera)
    function_choices = camera.symbols['setup_func_set_table']
    select_slot_row(camera, function_choices, FN_CUSTOM_SETTING_KEY)
    step(camera, 'EXE_M')
    for _ in range(3):
        if camera.word(NODE) == SETUP_LIST:
            break
        step(camera, 'LEFT')
    assert camera.word(NODE) == SETUP_LIST
    # Restore the I.Q. tab used by the rest of the walkthrough.
    step(camera, 'LEFT')
    for _ in range(SETUP_TAB):
        step(camera, 'UP')
    step(camera, 'RIGHT')
    assert camera.word(NODE) == camera.symbols['recmenu_image_table']
    leave_menu(camera)
    wait_for(camera, lambda: not word(camera, 'FM_cardioActive'), 'SD card stayed busy before Fn recall')

    step(camera, 'AE_L')
    chooser = camera.word(NODE)
    assert camera.word(chooser) >> 16 == SELECT_CUSTOM_SETTING_PROPERTY
    select_slot_row(camera, chooser, slot)
    step(camera, 'EXE_M')
    leave_menu(camera)


def recall_q(camera):
    wait_for(camera, lambda: not word(camera, 'FM_cardioActive'), 'SD card stayed busy before Q recall')
    open_quick_screen(camera)
    screen = camera.word(NODE)
    key, child = list(table_rows(camera, screen))[cursor(camera)]
    assert key == SELECT_CUSTOM_SETTING_ITEM and camera.word(child) >> 16 == SELECT_CUSTOM_SETTING_PROPERTY
    selected = camera.symbols['custom_selected_slot']
    # The native Q selector opens at BASE (7) even after an I.Q. or Fn recall.
    assert camera.board.read_physical(selected, 1)[0] == 7
    for slot in range(7):
        turn(camera, 1)
        assert camera.word(NODE) == screen
        assert camera.board.read_physical(selected, 1)[0] == slot
        assert_recipe_recalled(camera, slot)
    step(camera, 'EXE_M')
    leave_menu(camera)
    assert_recipe_recalled(camera, slot)


def set_halation_strength(camera, strength):
    table = open_iq(camera)
    for name in ('FILM EFFECT', 'HALATION', 'HALATION'):
        select_label(camera, table, name)
        step(camera, 'RIGHT')
        table = camera.word(NODE)
    select_label(camera, table, strength)
    step(camera, 'EXE_M')
    leave_menu(camera)


def assert_saved_look_matches_manual_jpeg(camera, tmp_path):
    from decomp.mods.film_grain.xpp.tests.test_film_effects_still import shoot
    from tools.walkthroughs.jpegs import jpeg_segments

    def capture(name):
        shots = word(camera, 'halation_shots')
        data = shoot(camera, name)
        assert word(camera, 'halation_shots') == shots + 1
        assert word(camera, 'halation_last_status') == 0
        assert word(camera, 'halation_last_lit') > 0
        pixels = [(marker, data[offset:offset + length])
                  for marker, offset, length in jpeg_segments(data)
                  if marker in (0xc0, 0xc2, 0xc4, 0xda, 0xdb)]
        assert {marker for marker, _ in pixels}.issuperset({0xc4, 0xda, 0xdb})
        assert any(marker in (0xc0, 0xc2) for marker, _ in pixels)
        return pixels

    camera.root = tmp_path
    recalled = capture('recalled')
    set_halation_strength(camera, 'OFF')
    assert halation(camera) == (0, STRONG_RED[1])
    set_halation_strength(camera, 'STRONG')
    assert halation(camera) == STRONG_RED
    assert capture('manual') == recalled


def test_save_setting_control_native_recall_and_stock_fallback(tmp_path):
    build = mod_ninja_xpp.build(BUILD)
    manifest = json.loads((build / 'manifest.json').read_text())
    target = json.loads((registry.ROOT / 'decomp/mods/targets' / f'{FIRMWARE}.json').read_text())
    symbols = {name: int(value, 16)
               for name, value in {**target['symbols'], **manifest['symbols']}.items()}
    xpp_mods.compose_card(FIRMWARE, build, tmp_path / 'sd-card')
    pin_map = {f'c{slot + 1}': item[0] for slot, item in enumerate(FAVORITES)}
    pin_map['c7'] = 'MISSING.JSN'
    sd_card_files = {
        f'FUJIMOD/RECIPES/{filename}': recipe_file(name, 'dr100', halation_strength=strength, halation_color=color)
        for filename, name, strength, color, _ in FAVORITES
    }
    sd_card_files.update({
        'FUJIMOD/RECIPES/B.JSN': recipe_file('Invalid', 'unknown'),
        'FUJIMOD/RECIPES/C.JSN': recipe_file('Automatic', 'dr_auto'),
        'FUJIMOD/SETTINGS.JSN': json.dumps({'recipes': dict(pin_map, stock_imported=True)}).encode(),
    })
    initial_catalog = {(filename, name) for filename, name, *_ in FAVORITES} | {('C.JSN', 'Automatic')}
    board, options = boot_seeded((tmp_path / 'sd-card/ffboot.bin').read_bytes(), sd_card_files)
    try:
        facts = json.loads(stock_facts.firmware_file(registry.load(FIRMWARE), 'facts.json').read_text())['facts']
        camera = Camera(board, facts, options['xpp_adc']['samples'])
        camera.symbols = symbols
        camera.root = tmp_path
        wait_for(camera, lambda: word(camera, 'rx_state') == RX_READY,
                 'recipe catalog did not finish loading', attempts=80)
        assert word(camera, 'rx_count') == len(initial_catalog)
        assert {catalog_entry(camera, i) for i in range(len(initial_catalog))} == initial_catalog

        load_recipe(camera, 'Calm Light', {name for _, name in initial_catalog})
        assert catalog_entry(camera, word(camera, 'rx_loaded')) == ('A.JSN', 'Calm Light')
        assert halation(camera) == STRONG_RED
        assert_dynamic_range(camera, 1)

        idle_headroom = heap_headroom(camera)
        table = open_management(camera)
        menu_headroom = heap_headroom(camera)
        print(f'Stock C heap uncommitted bytes: REC {idle_headroom}, EDIT/SAVE CUSTOM SETTING {menu_headroom}')
        select_label(camera, table, 'SAVE CURRENT AS NEW')
        camera.press('EXE_M', until=lambda: word(camera, 'rx_save_pending') != 0)
        assert word(camera, 'rx_save_pending') and word(camera, 'rx_count') == len(initial_catalog)
        assert status_text(camera) == 'SAVES ON EXIT'
        # A second save while the first waits for the menu to close is refused as waiting, not BUSY.
        camera.press('EXE_M', until=lambda: status_text(camera) != 'SAVES ON EXIT')
        assert status_text(camera) == 'CLOSE THE MENU FIRST'
        leave_menu(camera)
        wait_for(camera, lambda: word(camera, 'rx_count') == len(initial_catalog) + 1
                 and not word(camera, 'rx_save_pending'),
                 'SAVE CURRENT AS NEW did not publish a new catalog entry')
        # The landed save clears its row's status (it used to stay on the row, reading BUSY).
        wait_for(camera, lambda: status_text(camera) == '', 'the save status stayed after the save landed')
        filename, saved_name = catalog_entry(camera, len(initial_catalog))
        assert saved_name == 'MY RECIPE 1'
        wait_for(camera, lambda: not word(camera, 'FM_cardioActive'), 'SD card stayed busy after save')
        saved = json.loads(bytes(board.native.card_read('sd', f'FUJIMOD/CSETTING/{filename}')))
        assert saved['name'] == saved_name
        assert saved['halation']['strength'] == 'strong'
        assert saved['halation']['color'] == 'red'

        set_halation_control(camera, 'GLOBAL')
        load_recipe(camera, 'Automatic')
        assert halation(camera) == STRONG_RED
        assert_dynamic_range(camera, 0)

        set_halation_control(camera, 'FROM CUSTOM SETTING')
        load_recipe(camera, 'Automatic')
        assert halation(camera) == OFF_WARM
        load_recipe(camera, saved_name)
        assert halation(camera) == STRONG_RED

        # A missing SD card recipe uses the native C7 fields and leaves
        # the mod's effect intact. Give the live DR a different value first.
        set_halation_control(camera, 'GLOBAL')
        load_recipe(camera, 'Automatic')
        assert_dynamic_range(camera, 0)
        recall_iq(camera, 6)
        wait_for(camera, lambda: word(camera, 'rx_active') == 6, 'missing-file C7 recall did not select C7')
        assert word(camera, 'rx_loaded') == 0xffffffff
        assert_dynamic_range(camera, 1)
        assert halation(camera) == STRONG_RED
        set_halation_control(camera, 'FROM CUSTOM SETTING')

        load_recipe(camera, FAVORITES[6][1])
        pin_current_to_c7(camera)
        recall_fn(camera, 3)
        assert_recipe_recalled(camera, 3)
        print('Native Fn and missing-file fallback passed')
        recall_q(camera)
        print('Native Q recall visited C1–C7')
        recall_iq(camera, 0)
        assert_recipe_recalled(camera, 0)
        assert_saved_look_matches_manual_jpeg(camera, tmp_path)
        assert word(camera, 'xpp_menu_status') == 0
    finally:
        board.close()
