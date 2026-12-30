"""Save and recall SD card films through the X-T20's native custom slots."""
import json
import sys
from contextlib import contextmanager
from pathlib import Path

import pytest

from decomp.tools import mod_ninja_xpp
from fujimod._native.emulator import NativeError
from tools.sd_boot import xpp_mods

from decomp.mods.recipes.xpp.tests.test_full import (
                                  Camera, FIRMWARE, NODE, RX_READY, SETUP_LIST, SETUP_TAB,
                                  available, boot_seeded, catalog_entry, cursor, label, leave_menu, load_recipe, open_iq,
                                  open_management, open_quick_screen, page_title, recall_fn, recall_iq, registry,
                                  select_label, select_row, select_slot_row, step, table_rows, turn, wait_for, word,
                              )
from decomp.mods.lib.menu.xpp.tests.xt20_camera import POLL_COUNTER

MODS = Path(__file__).resolve().parents[3]
from decomp.mods.film_sims.xpp.tests.film_camera import BANKS, FILM, STILL, STILL_BYTES, still_matrix  # noqa: E402
from tools import stock_facts

PROFILE_COPY_TEST = Path(__file__).resolve().parent / 'profile_copy_test'
BUILD = mod_ninja_xpp.Request(
    ('recipes', 'menu-order', 'card-films', 'hide-films', PROFILE_COPY_TEST),
    target=FIRMWARE, region='located-0')
pytestmark = [
    pytest.mark.skipif(available() is not None, reason='needs xt20-211 and Arm GNU 13.2.Rel1'),
    pytest.mark.timeout(1800, method='thread'),
    pytest.mark.ninja_build(BUILD),
]

FIRST_KEY = 0x27  # Seven built-in films precede the SD card rows.
PROVIA_MATRIX = [1033, -87, 78, -72, 1155, -59, 76, -275, 1223]
SOURCES = (
    ('201FIRST.JSN', 'First Film', [1200, -150, -26, -60, 1110, -26, 10, -200, 1214]),
    ('212NEXT.JSN', 'Second Film', [950, 120, -46, -20, 950, 94, 32, -95, 1087]),
)
SETTINGS = 'FUJIMOD/SETTINGS.JSN'
BUILTIN_RECIPE = MODS / 'recipes/optional/preloaded/FUJIMOD/RECIPES/CUBANNEG.JSN'
BUILTIN_RECIPE_PATH = 'FUJIMOD/RECIPES/CUBANNEG.JSN'
CLASSIC_NEGATIVE_KEY = 0x21
TARGET = xpp_mods.load_target(FIRMWARE)
CUSTOM_SLOTS = int(TARGET['audit']['persistent']['canonical_custom_slots']['address'], 16)
# custom_profile_copy's active profile records start at settings_bank0 + 0xf44.
PROFILE_SLOTS = int(TARGET['audit']['persistent']['settings_bank0']['address'], 16) + 0xf44
SLOT_STRIDE = 0x100
# backup_set_field(0x1d4) at 0xbc6fcc writes the custom record's +0x29 film byte.
SLOT_FILM = 0x29
# Stock input row 0x0b at 0xf79c68 translates to KEY_CARD_DET at 0xec6e10.
CARD_DETECT = (10, 4)  # Active low. The graph's SD contacts do not drive this GPIO.


@contextmanager
def boot(ffboot, symbols, files, expected_count, root, *, medium=None):
    board, options = boot_seeded(ffboot, files, card_medium=medium)
    try:
        facts = json.loads(stock_facts.firmware_file(registry.load(FIRMWARE), 'facts.json').read_text())['facts']
        camera = Camera(board, facts, options['xpp_adc']['samples'])
        camera.symbols = symbols
        camera.root = root
        wait_for(camera, lambda: word(camera, 'rx_state') == RX_READY
                 and word(camera, 'film_card_shown') == expected_count
                 and word(camera, 'rx_loaded_resume_state') == 2
                 and not word(camera, 'FM_cardioActive'), 'SD card catalog did not settle', attempts=100)
        yield camera
    finally:
        board.close()


def settings(camera):
    try:
        return json.loads(bytes(camera.board.native.card_read('sd', SETTINGS)))
    except NativeError:
        return {}


def saved_film(camera):
    values = settings(camera).get('stock_choices', {}).get('current', {}).get('values', [])
    return next((row['value'] for row in values if row['setting'] == 'film_simulation'), None)


def slot_film(camera, slot):
    values = settings(camera).get('stock_choices', {}).get(f'c{slot + 1}', {}).get('values', [])
    return next((row['value'] for row in values if row['setting'] == 'film_simulation'), None)


def profile_copy_stock(camera, previous_samples):
    wait_for(camera, lambda: word(camera, 'profile_copy_test_samples') > previous_samples,
             'custom-profile recall stock value was not sampled')
    assert word(camera, 'profile_copy_test_register_result') == 0
    assert word(camera, 'profile_copy_test_post_result') == 0
    return word(camera, 'profile_copy_test_stock')


def open_film_picker(camera):
    iq = open_iq(camera)
    select_slot_row(camera, iq, 24)  # FILM SIMULATION
    step(camera, 'RIGHT')
    return camera.word(NODE)


def select_film(camera, key):
    picker = open_film_picker(camera)
    select_slot_row(camera, picker, key)
    step(camera, 'EXE_M')
    leave_menu(camera)


def save_and_pin(camera, slot, film_file):
    table = open_management(camera)
    select_label(camera, table, 'SAVE CURRENT AS NEW')
    count = word(camera, 'rx_count')
    camera.press('EXE_M', until=lambda: word(camera, 'rx_save_pending') != 0)
    leave_menu(camera)
    wait_for(camera, lambda: word(camera, 'rx_count') == count + 1
             and word(camera, 'rx_loaded') == count
             and not word(camera, 'rx_save_pending') and not word(camera, 'FM_cardioActive'),
             'recipe was not saved')
    filename, _ = catalog_entry(camera, word(camera, 'rx_loaded'))
    path = f'FUJIMOD/CSETTING/{filename}'
    assert json.loads(bytes(camera.board.native.card_read('sd', path)))['film_simulation'] == film_file

    table = open_management(camera)
    select_label(camera, table, 'CURRENT')
    step(camera, 'RIGHT')
    select_label(camera, camera.word(NODE), 'PIN TO')
    step(camera, 'RIGHT')
    select_label(camera, camera.word(NODE), f'C{slot + 1}')
    step(camera, 'EXE_M')
    question = camera.word(NODE)
    assert page_title(camera, question) in (f'PIN TO C{slot + 1}?', f'REPLACE C{slot + 1}?')
    select_label(camera, question, 'REPLACE' if 'REPLACE' in page_title(camera, question) else 'PIN')
    step(camera, 'EXE_M')
    leave_menu(camera)
    wait_for(camera, lambda: not word(camera, 'FM_cardioActive')
             and settings(camera).get('recipes', {}).get(f'c{slot + 1}') == filename, 'slot pin was not saved')
    assert camera.board.read_physical(CUSTOM_SLOTS + SLOT_STRIDE * slot + SLOT_FILM, 1)[0] == 0
    return path


def pin_current(camera, slot):
    table = open_management(camera)
    select_label(camera, table, 'CURRENT')
    step(camera, 'RIGHT')
    recipe = camera.word(NODE)
    select_label(camera, recipe, 'PIN TO')
    step(camera, 'RIGHT')
    pins = camera.word(NODE)
    select_label(camera, pins, f'C{slot + 1}')
    step(camera, 'EXE_M')
    question = camera.word(NODE)
    title = page_title(camera, question)
    action = 'REPLACE' if title.startswith('REPLACE ') else 'PIN'
    select_label(camera, question, action)
    step(camera, 'EXE_M')
    leave_menu(camera)
    wait_for(camera, lambda: not word(camera, 'FM_cardioActive')
             and settings(camera).get('recipes', {}).get(f'c{slot + 1}') == 'CUBANNEG.JSN',
             f'C{slot + 1} did not retain the preloaded recipe')
    assert camera.board.read_physical(CUSTOM_SLOTS + SLOT_STRIDE * slot + SLOT_FILM, 1)[0] == 0
    assert camera.board.read_physical(PROFILE_SLOTS + SLOT_STRIDE * slot + SLOT_FILM, 1)[0] == 0


def unpin_current_recipe(camera, slot):
    table = open_management(camera)
    select_label(camera, table, 'CURRENT')
    step(camera, 'RIGHT')
    recipe = camera.word(NODE)
    select_label(camera, recipe, 'UNPIN')
    step(camera, 'RIGHT')
    question = camera.word(NODE)
    assert page_title(camera, question) == 'UNPIN RECIPE?'
    select_label(camera, question, 'UNPIN')
    step(camera, 'EXE_M')
    leave_menu(camera)
    wait_for(camera, lambda: not word(camera, 'FM_cardioActive')
             and not settings(camera).get('recipes', {}).get(f'c{slot + 1}'),
             f'C{slot + 1} recipe pin was not removed')


def hide_first(camera):
    step(camera, 'EXE_M')
    step(camera, 'LEFT')
    for _ in range(SETUP_TAB + 1):
        if cursor(camera) == SETUP_TAB:
            break
        step(camera, 'DOWN')
    step(camera, 'RIGHT')
    assert camera.word(NODE) == SETUP_LIST
    screen = camera.symbols['setup_show_table']
    row, = [i for i, (_, child) in enumerate(table_rows(camera, SETUP_LIST)) if child == screen]
    select_row(camera, SETUP_LIST, row)
    step(camera, 'RIGHT')
    row, = [i for i, _ in enumerate(table_rows(camera, screen))
            if label(camera, screen, i, 2) == 'FILM SIMULATION DISPLAY']
    select_row(camera, screen, row)
    step(camera, 'RIGHT')
    display = camera.word(NODE)
    row, = [i for i, _ in enumerate(table_rows(camera, display))
            if label(camera, display, i, 2) == 'CARD FILMS']
    select_row(camera, display, row)
    step(camera, 'RIGHT')
    table = camera.word(NODE)
    rows = [[label(camera, table, i, word_index) for word_index in (1, 2)]
            for i, _ in enumerate(table_rows(camera, table))]
    row, = [i for i, names in enumerate(rows) if any(name.upper() == 'HIDE FIRST FILM' for name in names)]
    select_row(camera, table, row)
    step(camera, 'EXE_M')
    leave_menu(camera)
    wait_for(camera, lambda: not word(camera, 'FM_cardioActive')
             and 201 in settings(camera).get('films', {}).get('hidden', []), 'film visibility was not saved')


def assert_still(camera, slot, matrix, key):
    assert word(camera, 'rx_active') == slot
    assert word(camera, 'film_choice_key') == key
    assert all(camera.board.read_physical(bank + FILM, 1)[0] == 0 for bank in BANKS)
    assert camera.shoot().startswith(b'\xff\xd8')
    assert still_matrix(bytes(camera.board.read_physical(STILL, STILL_BYTES))) == matrix


def assert_missing_film_label(camera):
    select_label(camera, open_management(camera), 'CURRENT')
    step(camera, 'RIGHT')
    select_label(camera, camera.word(NODE), 'EDIT/CHECK')
    step(camera, 'EXE_M')
    table = camera.word(NODE)
    select_label(camera, table, 'FILM SIMULATION')
    _, value = list(table_rows(camera, table))[cursor(camera)]
    assert label(camera, value, 0, 1) == 'MISSING FILM'
    camera.run(100_000_000)
    camera.save(camera.root / 'missing-film.png')
    leave_menu(camera)


def remove_card(camera):
    camera.board.native.card_contacts('sd', False, False)
    camera.board.native.xpp_gpio_input('gpio', *CARD_DETECT, True)
    camera.board.write_physical(POLL_COUNTER, (8).to_bytes(4, 'little'))
    # The stock image enters FORCE_POWOFF when the detect input changes.
    # The cold boot exercises processing after the film file disappears.
    with pytest.raises(NativeError, match='^supply off: power hold FFF10004 bit 0 released$'):
        camera.run(600_000_000)
    mode = camera.board.read_physical(camera.symbols['ui_mode'], 1)[0]
    assert mode == TARGET['audit']['modes']['FORCE_POWOFF'], mode
    assert all(camera.board.read_physical(bank + FILM, 1)[0] == 0 for bank in BANKS)


def test_native_recipe_card_films_survive_restart(tmp_path):
    build = mod_ninja_xpp.build(BUILD)
    manifest = json.loads((build / 'manifest.json').read_text())
    symbols = {name: int(value, 16) for name, value in
               (TARGET['symbols'] | manifest['symbols']).items()}
    xpp_mods.compose_card(FIRMWARE, build, tmp_path / 'sd-card')
    ffboot = (tmp_path / 'sd-card/ffboot.bin').read_bytes()
    film_files = {f'FUJIMOD/FILMS/{file}': json.dumps(dict(name=name, base='provia', matrix=matrix)).encode()
                  for file, name, matrix in SOURCES}
    initial_files = film_files | {SETTINGS: b'{"recipes":{"stock_imported":true}}'}
    with boot(ffboot, symbols, initial_files, 2, tmp_path) as camera:
        paths = []
        for slot, (film, _, _) in enumerate(SOURCES):
            select_film(camera, FIRST_KEY + slot)
            paths.append(save_and_pin(camera, slot, film))
        hide_first(camera)
        print('Saved and pinned both films and hid the first film')
        medium = camera.board.native.card_medium('sd')

    with boot(ffboot, symbols, None, 2, tmp_path, medium=medium) as camera:
        open_quick_screen(camera)
        turn(camera, 1)
        assert word(camera, 'rx_active') == 0
        turn(camera, 1)
        step(camera, 'EXE_M')
        leave_menu(camera)
        assert_still(camera, 1, SOURCES[1][2], FIRST_KEY + 1)

        picker = open_film_picker(camera)
        assert FIRST_KEY not in dict(table_rows(camera, picker))
        leave_menu(camera)
        recall_iq(camera, 0)
        assert_still(camera, 0, SOURCES[0][2], FIRST_KEY)
        recall_fn(camera, 1)
        assert_still(camera, 1, SOURCES[1][2], FIRST_KEY + 1)
        recall_iq(camera, 0)
        wait_for(camera, lambda: not word(camera, 'FM_cardioActive') and saved_film(camera) == 'card_201',
                 'active card film was not saved by number')
        print('Q, I.Q., and Fn recalls produced the expected still profiles after restart')
        missing = {path: bytes(camera.board.native.card_read('sd', path)) for path in (*paths, SETTINGS)}

        remove_card(camera)
        print('Ejecting the SD card preserved the stock PROVIA underlay')

    # Omit the lower number so the other film takes its old picker row.
    missing[f'FUJIMOD/FILMS/{SOURCES[1][0]}'] = film_files[f'FUJIMOD/FILMS/{SOURCES[1][0]}']
    # An authored recipe can use a unique display name before its film is loaded.
    missing[paths[1]] = json.dumps(dict(json.loads(missing[paths[1]]), film_simulation=SOURCES[1][1])).encode()
    with boot(ffboot, symbols, missing, 1, tmp_path) as camera:
        assert word(camera, 'film_sims_active') == 0
        recall_iq(camera, 1)
        assert_still(camera, 1, SOURCES[1][2], FIRST_KEY)
        recall_iq(camera, 0)
        assert_still(camera, 0, PROVIA_MATRIX, 0)
        assert_missing_film_label(camera)


def test_preloaded_recipe_loads_added_builtin_film(tmp_path):
    build = mod_ninja_xpp.build(BUILD)
    manifest = json.loads((build / 'manifest.json').read_text())
    symbols = {name: int(value, 16) for name, value in
               (TARGET['symbols'] | manifest['symbols']).items()}
    xpp_mods.compose_card(FIRMWARE, build, tmp_path / 'sd-card')
    ffboot = (tmp_path / 'sd-card/ffboot.bin').read_bytes()
    files = {
        BUILTIN_RECIPE_PATH: BUILTIN_RECIPE.read_bytes(),
        SETTINGS: b'{"recipes":{"stock_imported":true}}',
    }
    with boot(ffboot, symbols, files, 0, tmp_path) as camera:
        load_recipe(camera, 'Classic Cuban Neg')
        assert word(camera, 'film_choice_key') == CLASSIC_NEGATIVE_KEY


def test_pinned_recipe_recall_restores_added_builtin_film(tmp_path):
    build = mod_ninja_xpp.build(BUILD)
    manifest = json.loads((build / 'manifest.json').read_text())
    symbols = {name: int(value, 16) for name, value in
               (TARGET['symbols'] | manifest['symbols']).items()}
    xpp_mods.compose_card(FIRMWARE, build, tmp_path / 'sd-card')
    ffboot = (tmp_path / 'sd-card/ffboot.bin').read_bytes()
    files = {
        BUILTIN_RECIPE_PATH: BUILTIN_RECIPE.read_bytes(),
        SETTINGS: b'{"recipes":{"stock_imported":true}}',
    }
    with boot(ffboot, symbols, files, 0, tmp_path) as camera:
        load_recipe(camera, 'Classic Cuban Neg')
        select_film(camera, CLASSIC_NEGATIVE_KEY)
        assert word(camera, 'film_choice_key') == CLASSIC_NEGATIVE_KEY
        pin_current(camera, 0)
        assert slot_film(camera, 0) == 'classic_neg'
        select_film(camera, 0)
        assert word(camera, 'film_choice_key') == 0
        recall_iq(camera, 0)
        wait_for(camera, lambda: word(camera, 'rx_active') == 0
                 and not word(camera, 'FM_cardioActive'), 'pinned C1 did not recall the recipe')
        assert word(camera, 'film_choice_key') == CLASSIC_NEGATIVE_KEY
        assert settings(camera).get('recipes', {}).get('c1') == 'CUBANNEG.JSN'
        unpin_current_recipe(camera, 0)
        select_film(camera, 0)
        assert word(camera, 'film_choice_key') == 0
        samples = word(camera, 'profile_copy_test_samples')
        recall_iq(camera, 0)
        wait_for(camera, lambda: word(camera, 'rx_active') == 0
                 and not word(camera, 'FM_cardioActive'), 'C1 did not recall the recipe')
        assert profile_copy_stock(camera, samples) == 0  # The stock getter sees PROVIA.
        assert word(camera, 'film_choice_key') == CLASSIC_NEGATIVE_KEY
        assert slot_film(camera, 0) == 'classic_neg'
        samples = word(camera, 'profile_copy_test_samples')
        recall_iq(camera, 1)
        profile_copy_stock(camera, samples)  # C2 keeps its native stock film value.
        assert word(camera, 'film_choice_key') == 0  # A slot from before carriage has no saved extra choice.
        camera.board.write_physical(PROFILE_SLOTS + SLOT_STRIDE * 0 + SLOT_FILM, b'\x01')
        select_film(camera, 0)
        samples = word(camera, 'profile_copy_test_samples')
        recall_iq(camera, 0)
        wait_for(camera, lambda: word(camera, 'rx_active') == 0
                 and not word(camera, 'FM_cardioActive'), 'C1 did not recall its changed stock underlay')
        assert camera.board.read_physical(PROFILE_SLOTS + SLOT_FILM, 1)[0] == 1
        assert profile_copy_stock(camera, samples) == 1  # The stock getter sees VELVIA.
        assert word(camera, 'film_choice_key') == 0  # VELVIA no longer supports the saved extra.
