"""Translation catalogs built from FM_ACTION and FM_MENU declarations."""
import json
import os
import re
from pathlib import Path
import shutil
import subprocess
from types import SimpleNamespace

import pytest

from decomp.mods.lib.actions import fm_declarations, fm_i18n
from decomp.mods.lib.actions.fm_i18n import CatalogError

LEAKS = '''
static const struct FM_ActionChoiceDeclaration colors[] = {
    {"WARM", 0, "Amber leaks."},
    {"RED", 1, .description = "Deep red leaks " "along one edge."},
    {"RAINBOW", 2, 0, "rainbow-v2"},
    {"+1", 3},
};
FM_ACTION(color, .label = "COLOR", .short_label = "CLR",
    .description = "The color of the leaks.",
    .value = &color, FM_CHOICES(colors));
FM_ACTION(reset, .label = "RESET", .run = Leaks_reset);
FM_MENU(leaks,
    PAGE("LIGHT LEAKS",
        VALUE(color),
        GROUP(more, "MORE", COMMAND(reset), INFO(count, "COUNT", Leaks_countText))));
FM_MENU_ATTACH(leaks, IN(screen_setup));
'''


def read(tmp_path, **sources):
    paths = {}
    for name, text in sources.items():
        paths[name] = tmp_path / f'{name}.c'
        paths[name].write_text(text)
    context = {str(path.resolve()): fm_declarations.default_argv(path, ())
               for path in paths.values()}
    return fm_declarations.read(
        sources, sources_of=lambda name, **_: ([], [paths[name]]), compile_context=context)


def test_declarations_keep_action_and_choice_descriptions(tmp_path):
    declarations = read(tmp_path, leaks=LEAKS)
    color = next(action for action in declarations.actions if action.name == 'color')
    assert color.description == 'The color of the leaks.'
    assert color.choice_descriptions == ('Amber leaks.', 'Deep red leaks along one edge.', None, None)


def test_source_catalog_keys_text_by_where_it_is_declared(tmp_path, monkeypatch):
    # No manifest names runtime text files here.
    monkeypatch.setattr(fm_i18n, 'MODS', tmp_path)
    catalog = fm_i18n.source_catalog(read(tmp_path, leaks=LEAKS))
    assert catalog == {
        'leaks/color.choice.RED': {'message': 'RED', 'description': 'Deep red leaks along one edge.'},
        'leaks/color.choice.WARM': {'message': 'WARM', 'description': 'Amber leaks.'},
        'leaks/color.choice.rainbow-v2': {'message': 'RAINBOW'},
        'leaks/color.label': {'message': 'COLOR', 'description': 'The color of the leaks.'},
        'leaks/color.short_label': {'message': 'CLR', 'description': 'A compact form of COLOR.'},
        'leaks/leaks.label': {'message': 'LIGHT LEAKS'},
        'leaks/leaks.more.count.label': {'message': 'COUNT'},
        'leaks/leaks.more.label': {'message': 'MORE'},
        'leaks/reset.label': {'message': 'RESET'},
    }
    assert list(catalog) == sorted(catalog)


def test_two_choices_with_one_name_are_refused(tmp_path):
    source = '''
static const struct FM_ActionChoiceDeclaration twins[] = {{"A", 0, 0, "same"}, {"B", 1, 0, "same"}};
FM_ACTION(twin, .label = "TWIN", .value = &twin, FM_CHOICES(twins));
'''
    with pytest.raises(CatalogError, match="two choices named 'same'"):
        fm_i18n.source_catalog(read(tmp_path, twins=source))


def test_catalog_text_is_canonical_and_keeps_non_ascii():
    text = fm_i18n.dumps({'b/x.label': {'message': '色彩'}, 'a/y.label': {'message': 'Y'}})
    assert text == ('{\n  "a/y.label": {\n    "message": "Y"\n  },\n'
                    '  "b/x.label": {\n    "message": "色彩"\n  }\n}\n')


def test_load_refuses_entries_that_are_not_webextension_messages(tmp_path):
    path = tmp_path / 'zh-Hans.json'
    path.write_text(json.dumps({'a/x.label': {'text': '甲'}}))
    with pytest.raises(CatalogError, match='needs an object with "message"'):
        fm_i18n.load(path)
    path.write_text(json.dumps({'a/x.label': {'message': 1}}))
    with pytest.raises(CatalogError, match='not a string'):
        fm_i18n.load(path)


def test_problems_report_empty_overlong_and_unknown_entries():
    source = {'a/x.label': {'message': 'X'}, 'a/x.short_label': {'message': 'X'}}
    catalog = {
        'a/x.label': {'message': '长' * 16},          # 48 UTF-8 bytes
        'a/x.short_label': {'message': '短' * 20},    # a pointer, not FM_Text: no limit
        'a/gone.label': {'message': ' '},
    }
    assert fm_i18n.problems(catalog, source, name='zh-Hans') == [
        'zh-Hans: a/x.label is 48 UTF-8 bytes; menu text holds at most 47',
        'zh-Hans: a/gone.label has an empty message',
        'zh-Hans: a/gone.label is not in the source catalog',
    ]
    assert fm_i18n.problems({'a/x.label': {'message': '长' * 15}}, source) == []


def test_merge_sources_refuses_one_key_with_two_texts(tmp_path):
    first, second = tmp_path / 'x70.json', tmp_path / 'xt5.json'
    first.write_text(fm_i18n.dumps({'a/x.label': {'message': 'X'}}))
    second.write_text(fm_i18n.dumps({'a/x.label': {'message': 'X'}, 'b/y.label': {'message': 'Y'}}))
    assert fm_i18n.merge_sources([first, second]) == {
        'a/x.label': {'message': 'X'}, 'b/y.label': {'message': 'Y'}}
    second.write_text(fm_i18n.dumps({'a/x.label': {'message': 'EKS'}}))
    with pytest.raises(CatalogError, match='differs'):
        fm_i18n.merge_sources([first, second])


def test_language_locales_follow_each_firmwares_own_setting_values(tmp_path):
    first_start = tmp_path / 'first-start.generated.json'
    first_start.write_text(json.dumps({'languages': [
        {'name': 'BKUP_LANGUAGE_ENGLISH', 'value': 1},
        {'name': 'BKUP_LANGUAGE_CHINA', 'value': 5},
        {'name': 'BKUP_LANGUAGE_JAPANESE', 'value': 0}]}))
    assert fm_i18n.language_locales(first_start) == {0: 'ja', 1: 'en', 5: 'zh-Hans'}
    first_start.write_text(json.dumps({'languages': [{'name': 'BKUP_LANGUAGE_KLINGON', 'value': 40}]}))
    with pytest.raises(CatalogError, match='BKUP_LANGUAGE_KLINGON has no locale'):
        fm_i18n.language_locales(first_start)


@pytest.mark.parametrize('firmware', sorted(
    path.parent for path in (fm_i18n.ROOT / 'fujimod/catalog/firmware').glob('*/*/first-start.generated.json')))
def test_every_recorded_stock_language_has_a_locale(firmware):
    locales = fm_i18n.language_locales(firmware / 'first-start.generated.json')
    assert len(set(locales.values())) == len(locales)


def test_the_checked_in_catalogs_pass(capsys):
    assert fm_i18n.main(['check']) == 0, capsys.readouterr().err


def test_a_body_specific_library_directory_keys_as_its_library(tmp_path, monkeypatch):
    monkeypatch.setattr(fm_i18n, 'MODS', tmp_path)
    action = fm_declarations.Action('quick_start', False, 'quick_start.c:1',
                                    label='"QUICK START"', owner='lib-quick-start/x70-110',
                                    captions=('OFF',), names=(None,))
    declarations = SimpleNamespace(actions=[action], nodes=[], inputs=[])
    assert fm_i18n.source_catalog(declarations) == {
        'lib-quick-start/quick_start.choice.OFF': {'message': 'OFF'},
        'lib-quick-start/quick_start.label': {'message': 'QUICK START'},
    }


def write_catalog(directory, locale, messages):
    directory.mkdir(exist_ok=True)
    (directory / f'{locale}.json').write_text(fm_i18n.dumps(
        {key: {'message': message} for key, message in messages.items()}), encoding='utf-8')


def test_locale_catalogs_read_every_locale_but_english(tmp_path):
    write_catalog(tmp_path, 'zh-Hans', {'leaks/color.label': '\u989c\u8272'})
    write_catalog(tmp_path, 'en', {'leaks/color.label': 'COLOR'})
    write_catalog(tmp_path, 'de', {'leaks/color.label': 'FARBE'})
    assert fm_i18n.locale_catalogs(tmp_path) == {
        'de': {'leaks/color.label': 'FARBE'}, 'zh-Hans': {'leaks/color.label': '\u989c\u8272'}}
    (tmp_path / 'empty').mkdir()
    assert fm_i18n.locale_catalogs(tmp_path / 'empty') == {}


def test_locale_catalogs_refuse_a_missing_directory(tmp_path):
    with pytest.raises(CatalogError, match='absent is missing'):
        fm_i18n.locale_catalogs(tmp_path / 'absent')


def test_locale_catalogs_refuse_text_menus_cannot_hold(tmp_path):
    write_catalog(tmp_path, 'zh-Hans', {'leaks/color.label': '\u989c' * 16})
    with pytest.raises(CatalogError, match='48 UTF-8 bytes'):
        fm_i18n.locale_catalogs(tmp_path)


def test_without_catalogs_or_languages_the_build_writes_no_pack(tmp_path):
    declarations = read(tmp_path, leaks=LEAKS)
    catalogs = {'zh-Hans': {'leaks/color.label': '\u989c\u8272'}}
    assert fm_i18n.language_pack(declarations, {}, {5: 'zh-Hans'}) is None
    assert fm_i18n.language_pack(declarations, catalogs, None) is None
    # No language of the camera has a catalog, or the catalog only repeats
    # the English.
    assert fm_i18n.language_pack(declarations, catalogs, {0: 'ja', 1: 'en'}) is None
    assert fm_i18n.language_pack(declarations, {'zh-Hans': {'leaks/color.label': 'COLOR'}},
                                 {5: 'zh-Hans'}) is None
    assert fm_i18n.pack_header_lines(None) == []
    assert '#define FM_TEXT_PACK_BYTES 0u' in fm_i18n.pack_data_header(None)


def test_the_extensions_header_carries_the_pack(tmp_path):
    """The sd-boot-v2-runtime locales extension compiles the pack from this header, word
    for word, and the image compiles the reader only with a pack."""
    declarations = read(tmp_path, leaks=LEAKS)
    pack = fm_i18n.language_pack(declarations, {'zh-Hans': {'leaks/color.label': '\u989c\u8272'}},
                                 {5: 'zh-Hans'})
    assert len(pack) % 4 == 0
    header = fm_i18n.pack_data_header(pack)
    assert f'#define FM_TEXT_PACK_BYTES {len(pack)}u' in header
    words = re.findall(r'0x[0-9a-f]{8}', header.split('{', 1)[1])
    assert b''.join(int(word, 16).to_bytes(4, 'little') for word in words) == pack
    assert fm_i18n.pack_header_lines(pack)[1:] == ['#define FM_TEXT_PACK 1',
                                                  f'#define FM_TEXT_PACK_BYTES {len(pack)}u']


def test_only_a_body_that_loads_the_pack_compiles_its_reader():
    """The run-once locales extension, and so the pack and the reader that
    FM_TEXT_PACK compiles, are built only for the bodies its block names; a
    body without it, such as the X-E2S, keeps the declared English and no
    reader code."""
    owner, targets = fm_i18n.pack_extension()
    assert owner == fm_i18n.MODS / 'sd-boot-v2-runtime/mod.json'
    assert targets == {'x70-110'}
    assert fm_i18n.delivers_pack('x70-110')
    for body in ('xe2s-111', 'xe2-411', 'x100t-111', 'x30-103'):
        assert not fm_i18n.delivers_pack(body), body


def test_the_generator_writes_the_pack_only_for_a_body_that_loads_it(tmp_path, monkeypatch):
    from decomp.mods.lib.actions import generate
    declarations = read(tmp_path, leaks=LEAKS)
    monkeypatch.setattr(generate, 'locale_catalogs',
                        lambda: {'zh-Hans': {'leaks/color.label': '\u989c\u8272'}})
    for body, packed in (('x70-110', True), ('xe2s-111', False)):
        files = dict(generate.outputs(declarations, (), {'name': body}))
        assert ('#define FM_TEXT_PACK 1' in files['fm_action_declarations.h']) is packed, body
        assert ('#define FM_TEXT_PACK_BYTES 0u' in files[fm_i18n.PACK_DATA_FILE]) is not packed, body


def test_a_new_locale_changes_only_the_pack_and_its_planned_size(tmp_path):
    """Adding a locale's catalog grows the pack the extension carries; the
    header the image compiles changes only in the size the memory plan holds
    for the pack's copy, so the image gains no code."""
    declarations = read(tmp_path, leaks=LEAKS)
    languages = {0: 'ja', 1: 'en', 5: 'zh-Hans'}
    zh = {'zh-Hans': {'leaks/color.label': '\u989c\u8272'}}
    both = dict(zh, ja={'leaks/color.label': '\u8272'})
    one, two = (fm_i18n.language_pack(declarations, catalogs, languages) for catalogs in (zh, both))
    assert len(two) > len(one)
    changed = set(fm_i18n.pack_header_lines(one)) ^ set(fm_i18n.pack_header_lines(two))
    assert changed == {f'#define FM_TEXT_PACK_BYTES {len(one)}u', f'#define FM_TEXT_PACK_BYTES {len(two)}u'}


INCLUDE = Path(__file__).resolve().parents[3]
READER = INCLUDE / 'lib/actions/fm_text_pack.c'
LANGUAGES = {0: 'ja', 1: 'en', 4: 'de', 5: 'zh-Hans'}


def _reader(tmp_path, declarations, pack):
    """lib/actions' fm_text_pack.c, compiled on the host against this build's
    header, with the camera's language and the pack as inputs."""
    compiler = os.environ.get('CC') or shutil.which('cc')
    if not compiler:
        pytest.skip('no host C compiler')
    generated = tmp_path / 'generated'
    generated.mkdir()
    (generated / 'fm_action_declarations.h').write_text(
        fm_declarations.action_header(declarations, fm_i18n.pack_header_lines(pack)))
    (generated / 'fm_menu_events.h').write_text('void FM_MenuChanged_emit(void);\n')
    (tmp_path / 'pack.bin').write_bytes(pack)
    nodes = len(declarations.nodes)
    (tmp_path / 'main.c').write_text('''
#include <stdio.h>
#include <stdlib.h>
#include "fm_action_declare.h"
#include "fm_text_pack.h"
const uint16_t FM_modActionCount = ACTIONS;
const char *FM_ModMenu_label(unsigned int index);
static unsigned int language;
unsigned int FM_Text_language(void) { return language; }
static int changes;
void FM_MenuChanged_emit(void) { ++changes; }
static const char *or_null(const char *text) { return text ? text : "(null)"; }
int main(int argc, char **argv)
{
    static uint32_t pack[16384];
    FILE *file = fopen(argv[1], "rb");
    unsigned int node;
    (void)fread(pack, 1, sizeof pack, file);
    fclose(file);
    language = (unsigned int)atoi(argv[2]);
    printf("%s|", or_null(FM_Text_translated(FM_TEXT_LABEL, 0)));
    FM_Text_setPack((const struct FM_TextPack *)pack);
    printf("%d|", changes);
    printf("%s|%s|", or_null(FM_Text_translated(FM_TEXT_LABEL, 0)), or_null(FM_Text_translated(FM_TEXT_SHORT_LABEL, 0)));
    printf("%s|%s|%s|", or_null(FM_Text_choice(0, 1)), or_null(FM_Text_choice(0, 0)), or_null(FM_Text_choice(0, 9)));
    printf("%s", or_null(FM_Text_translated(FM_TEXT_LABEL, 1)));
    for (node = 0; node < NODES; ++node) printf("|%s", or_null(FM_ModMenu_label(node)));
    for (int text = 3; text < argc; ++text) {
        const char *shown = FM_Text_runtime(argv[text]);
        printf("|%s", shown == argv[text] ? "(same)" : shown);
    }
    printf("\\n");
    return 0;
}
'''.replace('NODES', f'{nodes}u').replace('ACTIONS', str(len(declarations.actions))),
        encoding='utf-8')
    program = tmp_path / 'reader'
    built = subprocess.run([compiler, '-std=gnu99', '-Wall', '-Wextra', '-Werror', f'-I{generated}',
                            *(f'-I{INCLUDE / path}' for path in
                              ('lib/actions/include', 'lib/menu-kind/include', 'lib/event/include', 'include')),
                            str(READER), str(tmp_path / 'main.c'), '-o', str(program)],
                           capture_output=True, text=True)
    assert built.returncode == 0, built.stderr

    def shown(language, *runtime):
        return subprocess.run([str(program), str(tmp_path / 'pack.bin'), str(language), *runtime],
                              check=True, capture_output=True, text=True,
                              encoding='utf-8').stdout.strip().split('|')
    return shown


def test_the_pack_answers_in_the_cameras_language_and_falls_back_to_english(tmp_path):
    """The pack the build writes, read by the camera's reader: each text in
    the camera's language where its catalog translates it, null (English)
    elsewhere, in other languages and before the pack is set."""
    declarations = read(tmp_path, leaks=LEAKS)
    catalogs = {'de': {'leaks/color.label': 'FARBE'},
                'zh-Hans': {'leaks/color.label': '\u989c\u8272',
                            'leaks/color.choice.RED': '\u7ea2 "?" \\ 1',
                            'leaks/color.choice.WARM': 'WARM',
                            'leaks/leaks.more.label': '\u66f4\u591a',
                            'leaks/leaks.label': 'LIGHT LEAKS'}}
    pack = fm_i18n.language_pack(declarations, catalogs, LANGUAGES)
    shown = _reader(tmp_path, declarations, pack)
    nodes = [node.path for node in declarations.nodes]
    more = 8 + nodes.index('leaks.more')

    # The setting value plus one: 6 is Simplified Chinese.
    zh = shown(6)
    # English before the pack; then label translated, no short label, RED
    # translated with its quotes, question mark and backslash intact, WARM
    # repeats the English, no tenth choice, RESET untranslated.
    assert zh[:7] == ['(null)', '1', '\u989c\u8272', '(null)', '\u7ea2 "?" \\ 1', '(null)', '(null)']
    assert zh[7] == '(null)' and zh[more] == '\u66f4\u591a'
    # LIGHT LEAKS repeats the English: no entry.
    assert zh[8 + nodes.index('leaks')] == '(null)'
    de = shown(5)
    assert de[2:8] == ['FARBE', '(null)', '(null)', '(null)', '(null)', '(null)'] and de[more] == '(null)'
    # English, Japanese without a catalog, unknown and out of range.
    for language in (2, 1, 0, 3, 7, 99):
        assert set(shown(language)[2:]) == {'(null)'}, language


def test_target_languages_come_from_the_firmwares_first_start_catalog(tmp_path):
    firmware = tmp_path / 'firmware'
    (firmware / 'x70/1.10').mkdir(parents=True)
    (firmware / 'x70/1.10/first-start.generated.json').write_text(json.dumps(
        {'firmware_id': 'x70-110', 'languages': [{'name': 'BKUP_LANGUAGE_CHINA', 'value': 5}]}))
    assert fm_i18n.first_start_catalog('x70-110', firmware) == firmware / 'x70/1.10/first-start.generated.json'
    assert fm_i18n.first_start_catalog('xe2-411', firmware) is None
    assert fm_i18n.target_languages('no-such-firmware') == (None, None)




RUNTIME = '''
static const char *const guides[] = {FM_N("GRID 9"), FM_N("NONE"), FM_N("+1")};
static const char *paused(void) { return FM_T("PAUSED"); }
static const char *escaped(void) { return FM_N("SAY \\"HI\\""); }
static const struct FM_ActionChoiceDeclaration modes[] = {{"OFF", 0}, {"ON", 1}};
FM_ACTION(mode, .label = "MODE", .value = &mode, FM_CHOICES(modes));
'''


def runtime_tree(tmp_path, monkeypatch):
    """A decomp/mods of one mod that marks runtime text and one library whose
    manifest names a file of longer text."""
    mods = tmp_path / 'mods'
    (mods / 'guide').mkdir(parents=True)
    (mods / 'guide/mod.json').write_text('{"name": "guide"}')
    source = mods / 'guide/menu.c'
    source.write_text(RUNTIME)
    (mods / 'lib/films').mkdir(parents=True)
    (mods / 'lib/films/lib.json').write_text(
        '{"translated_text": {"description": {"file": "lines.json", "field": "films"}}}')
    (mods / 'lib/films/lines.json').write_text('{"films": {"acros": ["Shoots in black", "and white."]}}')
    monkeypatch.setattr(fm_i18n, 'MODS', mods)
    context = {str(source.resolve()): fm_declarations.default_argv(source, ())}
    return fm_declarations.read(['guide'], sources_of=lambda name, **_: ([], [source]),
                                compile_context=context)


def test_marked_literals_and_manifest_text_are_runtime_text(tmp_path, monkeypatch):
    declarations = runtime_tree(tmp_path, monkeypatch)
    catalog = fm_i18n.source_catalog(declarations)
    runtime = {key: entry['message'] for key, entry in catalog.items() if '/text.' in key
               or '/description.' in key}
    assert runtime == {'guide/text.GRID 9': 'GRID 9', 'guide/text.NONE': 'NONE',
                       'guide/text.PAUSED': 'PAUSED', 'guide/text.SAY "HI"': 'SAY "HI"',
                       'lib-films/description.acros': 'Shoots in black\nand white.'}
    assert fm_i18n.text_inputs() == [tmp_path / 'mods/lib/films/lib.json',
                                     tmp_path / 'mods/lib/films/lines.json']


def test_the_pack_translates_runtime_text_by_its_english(tmp_path, monkeypatch):
    """FM_Text_runtime finds marked text, several-line text and a fixed
    choice's caption by their English bytes, and gives other text back."""
    declarations = runtime_tree(tmp_path, monkeypatch)
    catalogs = {'zh-Hans': {'guide/text.GRID 9': '\u663e\u793a9\u683c',
                            'guide/text.PAUSED': '\u5df2\u6682\u505c',
                            'guide/mode.choice.OFF': '\u5173',
                            'lib-films/description.acros': '\u9ed1\u767d\n\u62cd\u6444\u3002'}}
    assert not fm_i18n.problems({key: {'message': text} for key, text in catalogs['zh-Hans'].items()},
                                fm_i18n.source_catalog(declarations))
    pack = fm_i18n.language_pack(declarations, catalogs, LANGUAGES)
    shown = _reader(tmp_path, declarations, pack)
    queries = ('GRID 9', 'PAUSED', 'OFF', 'Shoots in black\nand white.', 'NONE', 'GRID', '', 'ZZZ')
    assert shown(6, *queries)[-len(queries):] == [
        '\u663e\u793a9\u683c', '\u5df2\u6682\u505c', '\u5173', '\u9ed1\u767d\n\u62cd\u6444\u3002',
        '(same)', '(same)', '(same)', '(same)']
    # Another language, and a locale without runtime text, give the English back.
    assert shown(1, *queries)[-len(queries):] == ['(same)'] * len(queries)


def test_one_english_text_translated_two_ways_is_refused(tmp_path, monkeypatch):
    declarations = runtime_tree(tmp_path, monkeypatch)
    (tmp_path / 'mods/lib/films/other.c').write_text('static const char *n = FM_N("GRID 9");')
    declarations.inputs.append(tmp_path / 'mods/lib/films/other.c')
    catalogs = {'zh-Hans': {'guide/text.GRID 9': 'A', 'lib-films/text.GRID 9': 'B'}}
    with pytest.raises(CatalogError, match="'GRID 9' is translated as both"):
        fm_i18n.language_pack(declarations, catalogs, LANGUAGES)


def test_several_line_text_is_not_held_to_menu_text_bytes():
    catalog = {'lib-films/description.acros': {'message': '\u9ed1' * 9 + '\n' + '\u767d' * 9},
               'guide/text.LONG': {'message': '\u9ed1' * 16}}
    assert fm_i18n.problems(catalog) == [
        'catalog: guide/text.LONG is 48 UTF-8 bytes; menu text holds at most 47']
