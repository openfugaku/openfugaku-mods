"""lib/films on the X-T20 2.11 (../README.md), build-level (no firmware execution):

- The shared film-sims mod builds for xt20-211 through lib/films' "xpp" object: seven extra
  FILM SIMULATION keys 0x20..0x26 standing on PROVIA (lib/menu-stock-choices' film
  binding), labelled with the generator's names, and lib/films/xt20's processing hooks;
  then ten card-film keys 0x27..0x30, labelled by RAM texts cards.c writes.
- The shared card-films mod builds through its "xpp" object: lib/films/files, the shared
  loader and parser, lib/films' X-T20 publisher, the X-T20 settings processor name.
- Its audit declares the stock apply's bank writes and the boot table walk's reads of the
  binding's restated rows.
- XT20's shared picker covers all seven body built-ins with PROVIA underneath; native look and
  selection coverage lives in test_films_graph.py.
"""
import json
import sys
from pathlib import Path

import pytest

from tools.sd_boot.xpp_mods import ModMemory

MODS = Path(__file__).resolve().parents[4]
ASPECT_TESTS = MODS / 'aspect-ratio' / 'xpp' / 'tests'

from decomp.mods.lib.menu.xpp.tests.xt20_camera import FIRMWARE, available  # noqa: E402

pytestmark = pytest.mark.skipif(available() is not None, reason=f'needs {FIRMWARE} and Arm GNU 13.2.Rel1')

FILM, PROVIA, FIRST, FILMS, CARDS = 0x1d4, 0, 0x20, 7, 10
COUNT = FILMS + CARDS
GENERATOR = MODS / 'film-sims' / 'xpp'
XT20_SETTING_WRITES = ['settings_bank0', 'settings_bank_slots', 'settings_bank0_mirror', 'canonical_block',
                       'canonical_custom_slots', 'custom_journal_buffers']


def _build(directory):
    from decomp.tools import mod_ninja_xpp
    build = mod_ninja_xpp.build(mod_ninja_xpp.Request(
        (directory,), target=FIRMWARE, mode='image', region='located-0'))
    return json.loads((build / 'manifest.json').read_text()), build


@pytest.fixture(scope='module')
def shared():
    return _build(MODS / 'film-sims')


def test_the_films_are_extra_keys_over_provia(shared):
    manifest, build = shared
    symbols = {name: int(value, 16) for name, value in manifest['symbols'].items()}
    memory = ModMemory(build, manifest)
    binding, first, count, likes, labels = memory.words(symbols['film_rows'], 5)
    assert binding == symbols['xpp_stock_list_film_simulation']
    assert (first, count) == (FIRST, COUNT)
    assert memory.words(likes, COUNT) == [PROVIA] * COUNT
    assert labels == symbols['film_labels']
    setting = memory.word(binding)
    assert setting == FILM
    # By path: another test in the same worker may already have imported a module named generate.
    import importlib.util
    spec = importlib.util.spec_from_file_location('film_sims_xpp_generate', GENERATOR / 'generate.py')
    generate = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(generate)
    for film in generate.FILMS:                      # the labels film_labels.generated.c names
        label = generate.film_label(film, 'xt20')
        assert any(label.encode() + b'\0' in data for _, data in memory.regions), label
    stride = 6                                       # struct xpp_menu_stock_label words
    texts = memory.words(labels, stride * COUNT)
    names, details = symbols['film_card_names'], symbols['film_card_details']
    for slot in range(CARDS):                        # card rows: the RAM texts, 8 bytes each
        row = stride * (FILMS + slot)
        assert texts[row:row + 2] == [names + 8 * slot, details + 8 * slot]


def test_processing_and_one_selector_are_linked(shared):
    manifest, _ = shared
    names = set(manifest['symbols'])
    assert {'film_slot_hook', 'xt20_film_recipes', 'film_register_builtin'} <= names
    assert 'film_children' not in names           # named only in a dropped X70 walkthrough record


def test_the_audit_declares_bank_writes_and_boot_walk_reads(shared):
    manifest, _ = shared
    audit, = manifest['audit']['mods']
    assert audit['name'] == 'film-sims'
    assert audit['modes'] == ['REC', 'PLAY', 'SETUP_REC', 'SETUP_PLAY']
    # The X-T20 stock save also refreshes the bank mirror, canonical block and custom journal.
    assert [w['name'] for w in audit['persistent_writes']] == XT20_SETTING_WRITES
    # Shared-menu objects have separate ownership checks; this is the film binding's exact set.
    assert {(r['data'], r['reader']) for r in audit['stock_reads']
            if r['data'].startswith('xpp_stock_film_')} == {
        ('xpp_stock_film_menu_rows', 'menu_table_boot_row_read'),
        ('xpp_stock_film_fn_rows', 'menu_table_boot_row_read'),
        ('xpp_stock_film_quick_rows', 'menu_table_boot_row_read'),
        ('xpp_stock_film_menu_rows', 'menu_row_info_read_6'),
        ('xpp_stock_film_menu_rows', 'menu_row_info_read_7'),
        ('xpp_stock_film_menu_rows', 'menu_row_count_read_2'),
        ('xpp_stock_film_menu_rows', 'menu_row_count_read_3'),
        ('xpp_stock_film_menu_rows', 'menu_option_info_read_7'),
        ('xpp_stock_film_menu_rows', 'menu_value_resource_read_2'),
        ('xpp_stock_film_menu_rows', 'menu_value_resource_read_4'),
        ('xpp_stock_film_menu_rows', 'menu_value_resource_read_8'),
        ('xpp_stock_film_menu_rows', 'menu_row_availability_read_2'),
        ('xpp_stock_film_menu_records', 'menu_value_resource_read_3'),
    }


@pytest.fixture(scope='module')
def cards():
    return _build(MODS / 'card-films')


def test_card_films_link_the_shared_loader_and_the_xt20_publisher(cards):
    manifest, build = cards
    names = set(manifest['symbols'])
    assert {'FM_FilmRecords_begin', 'FM_FilmDocument_parse', 'film_user_store', 'film_user_publish',
            'film_card_recipes', 'film_register_cards', 'film_register_builtin', 'film_slot_hook'} <= names
    assert 'film_children' not in names and 'film_user_by_description' not in names   # X70 publisher
    memory = ModMemory(build, manifest)
    assert any(b'xprocessor-pro\0' in data for _, data in memory.regions)  # processor override
    assert any(b'FUJIMOD\\FILMS\0' in data for _, data in memory.regions)


def test_card_films_declare_the_film_choice_audit(cards):
    manifest, _ = cards
    audit, = manifest['audit']['mods']
    assert audit['name'] == 'card-films'
    # The X-T20 stock save also refreshes the bank mirror, canonical block and custom journal.
    assert [w['name'] for w in audit['persistent_writes']] == XT20_SETTING_WRITES
    # The media task copies lib/cardio's listing payloads out of the mod region.
    assert {(r['data'], r['reader']) for r in audit['stock_reads']
            if r['data'].startswith('cardio_find_')} == {
        (data, f'app_copy_bytes_read_{index}')
        for data in ('cardio_find_first', 'cardio_find_next') for index in range(1, 10)}
