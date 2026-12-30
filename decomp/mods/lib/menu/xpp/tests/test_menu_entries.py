"""lib/menu's X-T20 engine (lib/menu/xpp): build-level checks (no firmware execution).

Two mods that both link the engine (lib/menu) get one copy of it and its hooks, and
an entry is collected beside the declared rows' items. The menu behavior on the graph
board is covered by the other tests beside this one."""
import json

import pytest

from tools import firmware_registry as registry

FIRMWARE = 'xt20-211'
ASPECT = registry.ROOT / 'decomp/mods/aspect-ratio'
TARGET = registry.ROOT / 'decomp/mods/targets' / f'{FIRMWARE}.json'
SECOND = r'''
#include "xpp_menu_entries.h"
static unsigned int value;
static unsigned int get(void) { return value; }
static void set(unsigned int v) { value = v; }
static const char *const values[] = { "OFF", "ON" };
XPP_MENU_ENTRY(a_first_entry, .title = "TEST", .count = 2, .values = values, .get = get, .set = set);
'''


def _build(*mods):
    try:
        from decomp.tools import mod_ninja_xpp
        build = mod_ninja_xpp.build(mod_ninja_xpp.Request(
            tuple(mods), target=FIRMWARE, mode='image', region='located-0'))
        return build, json.loads((build / 'manifest.json').read_text())
    except (OSError, KeyError) as error:
        pytest.skip(str(error))


def _mod(tmp_path, libs):
    directory = tmp_path / 'second'
    directory.mkdir()
    (directory / 'second.c').write_text(SECOND)
    (directory / 'mod.json').write_text(json.dumps(dict(name='second', targets=[FIRMWARE],
                                                        sources=['second.c'], libs=libs)))
    return directory


def test_two_mods_share_one_library_and_their_entries_sort_by_name(tmp_path):
    build, manifest = _build(ASPECT, _mod(tmp_path, ['menu']))
    names = [m['name'] for m in manifest['mods']]
    # The engine is one unit per build: lib/menu's X-T20 sources.
    assert names.count('lib-menu') == 1
    assert names.count('lib-xpp-settings') == 1
    engine, = [m for m in manifest['mods'] if m['name'] == 'lib-menu']
    assert [s['file'] for s in engine['sources']] == [
        'xpp/menu_entries.c', 'xpp/function_assignments.c', 'xpp/post.c', 'xpp/input.c',
        'xpp/footer_hints.c']
    symbols = {name: int(value, 16) for name, value in manifest['symbols'].items()}
    start, end = symbols['__xpp_menu_entries_start'], symbols['__xpp_menu_entries_end']
    from elftools.elf.elffile import ELFFile
    with (build / 'mods.elf').open('rb') as stream:
        declaration, = ELFFile(stream).get_section_by_name('.symtab').get_symbol_by_name('a_first_entry')
        entry_size = declaration['st_size']
    assert entry_size > 0
    # aspect-ratio's rows are declared nodes, which are items: the second mod's is the one entry.
    assert (symbols['a_first_entry'], end) == (start, start + entry_size)
    hooked = [w['symbol'] for w in manifest['words'] if w['kind'] != 'card-word']
    assert len(hooked) == len(set(hooked))   # each stock word patched once
    document = json.loads(TARGET.read_text())
    setup_save = int(document['symbols']['setup_save_table'], 16)
    fields = {field['name']: int(field['offset']) for field in document['menu_layout']['table_header']['fields']}
    for offset in (fields['rows'], fields['resources']):   # SETUP_SAVE_TBL's rows and resources, once each
        assert [w['address'] for w in manifest['words'] if w['address'] == hex(setup_save + offset)] == \
            [hex(setup_save + offset)]


def test_unknown_library_is_refused(tmp_path):
    with pytest.raises(ValueError, match='unknown library'):
        _build(_mod(tmp_path, ['no-such-library']))


def test_setup_root_and_save_data_have_distinct_popup_heads():
    from elftools.elf.elffile import ELFFile
    from tools.sd_boot.xpp_mods import ModMemory

    build, manifest = _build(ASPECT)
    memory = ModMemory(build, manifest)
    target = json.loads(TARGET.read_text())['symbols']
    save_data = int(target['setup_save_table'], 16)
    root = int(target['setup_table'], 16)
    with (build / 'mods.elf').open('rb') as stream:
        symbols = ELFFile(stream).get_section_by_name('.symtab').get_symbol_by_name('lists')
        address, = (symbol['st_value'] for symbol in symbols if memory.word(symbol['st_value']) == save_data)
    # The X-T20 ARM ABI uses 8 words per binding, with its popup index in word 4.
    bindings = memory.words(address, 24)
    assert bindings[4] == 0x34b
    assert (bindings[16], bindings[20]) == (root, 0x333)


TEXTS = r'''
#include "xpp_menu_entries.h"
XPP_MENU_TEXT(eterna_name, "ETERNA");
/* A resource record of a stock picker row the mod adds itself: name and description words. */
unsigned int film_row_resource[12] = { 0, 0, XPP_MENU_TEXT_WORD(eterna_name), XPP_MENU_TEXT_WORD(eterna_name) };
/* Kept through an entry (sections without a reference are dropped at link time). */
static unsigned int get(void) { return film_row_resource[2] != 0; }
static void set(unsigned int v) { (void)v; }
static const char *const values[] = { "OFF", "ON" };
XPP_MENU_ENTRY(b_texts_entry, .title = "TEXTS", .count = 2, .values = values, .get = get, .set = set);
'''


def test_a_declared_text_is_a_word_that_names_its_text(tmp_path):
    from tools.sd_boot.xpp_mods import ModMemory
    directory = tmp_path / 'texts'
    directory.mkdir()
    (directory / 'texts.c').write_text(TEXTS)
    (directory / 'mod.json').write_text(json.dumps(dict(name='texts', targets=[FIRMWARE],
                                                        sources=['texts.c'], libs=['menu'])))
    build, manifest = _build(ASPECT, directory)
    symbols = {name: int(value, 16) for name, value in manifest['symbols'].items()}
    memory = ModMemory(build, manifest)
    word = memory.word
    text = symbols['eterna_name']
    assert word(text) == 0x54787058                          # XPP_MENU_TEXT_MAGIC
    string = word(text + 4)
    assert memory.bytes(string, 7) == b'ETERNA\0'
    assert [word(symbols['film_row_resource'] + 4 * k) for k in (2, 3)] == [text, text]
