"""X70_MENU_ITEM declarations on an X-T20 card build (lib/menu-save-data's X-T20 side).

Build-level checks only: the item and its declaration stay in the card link under the
sections the linker keeps, and the item's fields are the ones the engine reads. The rows
and the menu behaviour on the graph board are covered by the sd-volume-name X-T20 tests.
A parent other than the SAVE DATA SET-UP node, and any X70 item field this body does not
implement, fail the build.
"""
import hashlib
import json
import struct
import subprocess

import pytest

FIRMWARE = 'xt20-211'
ITEM = r'''
#include "x70_menu.h"
#include "x70_menu_save_data.h"
#include "x70_save_data.h"

/* The shared sd-volume-name declaration's shape, against lib/save-data. */
static const struct x70_setting_choice test_item_choices[] = {{"on", 1}, {"off", 0}, {0, 0}};
static const char *const test_item_labels[] = {"ON", "OFF"};
X70_MENU_ITEM(test_item, VALUE) = {
    .parent = &ui_save_data_menu_node, .key = X70_SAVE_DATA_MENU_KEY(1), .label = "TEST ITEM",
    .file = &save_data_settings, .value = &save_data_date_card_name,
    .choices = test_item_choices, .choice_labels = test_item_labels,
};
'''


def _source(tmp_path, source, libs=('menu-save-data', 'save-data')):
    # pytest removes a passed test's directory and numbers the next one from the same name, so
    # parametrized cases would share a path (and so a build object directory) with other sources.
    identity = (source + json.dumps(libs)).encode()
    directory = tmp_path / f'item-{hashlib.sha256(identity).hexdigest()[:12]}'
    directory.mkdir()
    (directory / 'item.c').write_text(source)
    (directory / 'mod.json').write_text(json.dumps(dict(
        name='item', targets=[FIRMWARE], sources=['item.c'],
        libs=list(libs))))
    return directory


def _build(tmp_path, source, libs=('menu-save-data', 'save-data')):
    directory = _source(tmp_path, source, libs)
    try:
        from decomp.tools import mod_ninja_xpp
        build = mod_ninja_xpp.build(mod_ninja_xpp.Request(
            (directory,), target=FIRMWARE, mode='image', region='located-0'))
    except (OSError, KeyError) as error:      # no toolchain or no firmware image
        pytest.skip(str(error))
    except subprocess.CalledProcessError as error:
        raise ValueError((error.stdout or '') + (error.stderr or '')) from error
    return build, json.loads((build / 'manifest.json').read_text())


def _symbols(manifest):
    return {name: int(value, 16) for name, value in manifest['symbols'].items()}


def _memory(build, manifest):
    from tools.sd_boot.xpp_mods import ModMemory
    return ModMemory(build, manifest)


def test_an_x70_item_declaration_is_linked_with_its_fields(tmp_path):
    build, manifest = _build(tmp_path, ITEM)
    from tools.walkthroughs.inventory import MENU_ITEM_KINDS
    menu = json.loads((build / manifest['menu_manifest']['file']).read_text())
    assert MENU_ITEM_KINDS[menu['owner_constants']['FM_menu_kind_test_item']] == 'value'
    symbols = _symbols(manifest)
    memory = _memory(build, manifest)
    word = memory.word
    text = memory.text

    item = symbols['test_item']
    assert word(item) == symbols['ui_save_data_menu_node']        # .parent
    assert word(item + 4) == 0x8001                               # .key = X70_SAVE_DATA_MENU_KEY(1)
    assert text(word(item + 8)) == b'TEST ITEM'                   # .label
    assert word(item + 12) == symbols['save_data_settings']       # .file
    assert word(item + 16) == symbols['save_data_date_card_name']  # .value
    choices = word(item + 20)
    labels = word(item + 24)
    # struct x70_setting_choice: name, value, description (lib/settings; 12 bytes each).
    assert [text(word(choices + 12 * i)) for i in range(2)] == [b'on', b'off']
    assert [word(choices + 12 * i + 4) for i in range(2)] == [1, 0]
    assert word(choices + 24) == 0                                # zero name ends .choices
    assert [text(word(labels + 4 * i)) for i in range(2)] == [b'ON', b'OFF']

    # Both sections stay in the link, one record each: the item and its stable name.
    assert symbols['__x70_menu_items_end'] - symbols['__x70_menu_items_start'] == 136
    assert [word(item + offset) for offset in range(28, 136, 4)] == [0] * 27  # all unset fields
    assert symbols['__x70_menu_settings_end'] - symbols['__x70_menu_settings_start'] == 12
    declaration = symbols['__x70_menu_settings_start']
    assert word(declaration) == item
    assert text(word(declaration + 4)) == b'test_item'
    assert word(declaration + 8) == 0                               # no feature key

    # The engine that serves the item is linked with its own state and stock hooks.
    assert 'xpp_menu_status' in symbols
    assert {'bank_snapshot', 'menu_table_by_key', 'setp_apply_row'} <= \
        {w['symbol'] for w in manifest['words']}


def test_the_accepted_shared_fields_are_stored(tmp_path):
    """.changed is the callback the engine calls after a stored change; .short_label,
    .q_context_free and .q_assignable are accepted as the shared declarations set them."""
    source = ITEM.replace('X70_MENU_ITEM(test_item, VALUE) = {', '''void test_item_changed(int value);
void test_item_changed(int value) { (void)value; }
X70_MENU_ITEM(test_item, VALUE) = {
    .changed = test_item_changed, .short_label = "TEST", .q_context_free = 1, .q_assignable = 1,''')
    build, manifest = _build(tmp_path, source)
    symbols = _symbols(manifest)
    memory = _memory(build, manifest)
    word = memory.word
    text = memory.text

    item = symbols['test_item']
    assert word(item + 28) == symbols['test_item_changed']
    assert text(word(item + 32)) == b'TEST'
    assert [word(item + 36), word(item + 40)] == [1, 1]


CATALOG = r'''
#include "x70_menu.h"
#include "x70_menu_save_data.h"

unsigned int test_count(const struct x70_menu_item *item);
unsigned int test_count(const struct x70_menu_item *item) { (void)item; return 2; }
static const char *test_label(const struct x70_menu_item *item, unsigned int index)
{ (void)item; return index ? "B" : "A"; }
static void test_apply(const struct x70_menu_item *item, unsigned int index) { (void)item; (void)index; }
void test_checkpoint(const struct x70_menu_item *item) { (void)item; }
void test_restore(const struct x70_menu_item *item) { (void)item; }
const struct x70_menu_choices test_catalog = {
    test_count, test_label, 0, test_apply, 0, test_checkpoint, test_restore
};
X70_MENU_ITEM(test_item, VALUE) = {
    .parent = &ui_save_data_menu_node, .key = X70_SAVE_DATA_MENU_KEY(1), .label = "TEST ITEM",
    .dynamic_choices = &test_catalog, .choice_capacity = 4,
};
'''


def test_a_dynamic_catalog_item_is_linked(tmp_path):
    """The shared dynamic-choices declaration compiles against the engine's types
    (struct x70_menu_item and struct x70_menu_choices name them on this body)."""
    build, manifest = _build(tmp_path, CATALOG)
    symbols = _symbols(manifest)
    memory = _memory(build, manifest)
    word = memory.word

    item = symbols['test_item']
    assert word(item + 20) == 0 and word(item + 16) == 0          # no .choices, no .value
    catalog = symbols['test_catalog']
    assert word(item + 44) == catalog and word(item + 48) == 4    # .dynamic_choices, .choice_capacity
    assert word(catalog) == symbols['test_count']
    assert word(catalog + 8) == 0 and word(catalog + 16) == 0     # no current(), no allowed()
    assert word(catalog + 20) == symbols['test_checkpoint']
    assert word(catalog + 24) == symbols['test_restore']


def test_a_card_without_items_links_the_empty_sections(tmp_path):
    _, manifest = _build(tmp_path, ITEM.split('static const struct x70_setting_choice')[0])
    symbols = _symbols(manifest)
    assert symbols['__x70_menu_items_end'] == symbols['__x70_menu_items_start']
    assert symbols['__x70_menu_settings_end'] == symbols['__x70_menu_settings_start']


@pytest.mark.parametrize('field, expected', [
    ('.parent = &ui_shooting_menu_node,', 'ui_shooting_menu_node'),
    ('.parent = &save_data_settings,', 'xpp_menu_list'),
    ('.draw = 0,', "'draw'"),
])
def test_an_unsupported_item_fails_the_build(tmp_path, field, expected):
    """Only the parents of the linked binding libraries exist (this mod links
    lib/menu-save-data), and only the implemented item fields: another node is either
    undefined (the link error names it) or of another type, and any other field of the X70
    item is not declared."""
    source = ITEM.replace('.parent = &ui_save_data_menu_node,', field)
    assert source != ITEM
    try:
        _build(tmp_path, source)
    except (OSError, KeyError) as error:
        pytest.skip(str(error))
    except ValueError as error:
        assert expected in str(error)
    else:
        raise AssertionError(f'{field} built')


def test_an_item_can_anchor_its_list_row_after_a_stock_key(tmp_path):
    source = ITEM.replace('.key = X70_SAVE_DATA_MENU_KEY(1),',
                          '.key = X70_SAVE_DATA_MENU_KEY(1), '
                          '.setup_after_key = XPP_MENU_SETUP_AFTER_KEY(0x19),')
    build, manifest = _build(tmp_path, source)
    symbols = _symbols(manifest)
    memory = _memory(build, manifest)
    assert memory.word(symbols['test_item'] + 120) == 0x1a


@pytest.mark.parametrize('include_page', [False, True])
def test_features_row_resolves_only_the_selected_optional_parent(tmp_path, include_page):
    libs = ['features'] + (['fujimod-page'] if include_page else [])
    build, manifest = _build(tmp_path, '#include "x70_menu.h"\n', libs)
    symbols = _symbols(manifest)
    memory = _memory(build, manifest)
    row = symbols['fm_features_shooting_row']
    assert memory.word(row + 124) == 1
    assert memory.word(row + 52) == (symbols['fujimod_page_item'] if include_page else 0)
