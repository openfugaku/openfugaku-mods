"""The build's reading of FM_ACTION, FM_MENU and FM_MENU_ATTACH declarations."""
import json
from pathlib import Path
import re
import sys

import pytest

from decomp.mods.lib.actions import fm_declarations
from decomp.mods.lib.actions.fm_declarations import DeclarationError
from decomp.tools import mod_stock_occurrences

A = '''
static const struct FM_ActionChoiceDeclaration levels[] = {{"LOW", 0}, {"HIGH", 1}};
FM_ACTION(level, .label = "LEVEL", .value = &level, FM_CHOICES(levels));
FM_ACTION(check,
    .label = "CHECK, NOW", /* a comma in a label */
    .run = A_check);
FM_MENU(a_page,
    PAGE("A PAGE",
        VALUE(level),
        GROUP(more, "MORE", COMMAND(check), INFO(count, "COUNT", A_countText)),
        LINK(b_row)));
FM_MENU_ATTACH(a_page, IN(screen_setup));
// FM_MENU(commented_out, VALUE(level));
'''
B = '''
FM_ACTION(tone, .label = "TONE", .value = &tone, FM_CHOICES(tones));
FM_MENU(b_row, VALUE(tone));
FM_MENU_ATTACH(b_row, AFTER(a_page.more));
'''


def read(tmp_path, flags=(), *, target=None, **sources):
    paths = {}
    for name, text in sources.items():
        paths[name] = tmp_path / f'{name}.c'
        paths[name].write_text(text)
    # Each test source is read the way a build reads it: one preprocessor
    # command per source, with the flags the test gives.
    context = {str(path.resolve()): fm_declarations.default_argv(path, flags)
               for path in paths.values()}
    return fm_declarations.read(
        sources, target=target, sources_of=lambda name, **_: ([], [paths[name]]), compile_context=context)


def test_component_sources_reads_only_the_targets_sources(tmp_path, monkeypatch):
    directory = tmp_path / 'two-bodies'
    (directory / 'arch/aarch64').mkdir(parents=True)
    (directory / 'mod.json').write_text(json.dumps({'name': 'two-bodies'}))
    (directory / 'menu.c').write_text(
        'FM_ACTION(x70_action, .label = "X70");\n'
        'FM_MENU(x70_menu, VALUE(x70_action));\n'
        'FM_MENU_ATTACH(x70_menu, IN(setup));\n')
    (directory / 'arch/aarch64/menu.c').write_text(
        'FM_ACTION(body_action, .label = "BODY");\n'
        'FM_MENU(body_menu, VALUE(body_action));\n'
        'FM_MENU_ATTACH(body_menu, IN(setup));\n')
    monkeypatch.setattr(fm_declarations, 'MODS', tmp_path)
    declarations = fm_declarations.read([directory], target={'name': 'x70-110'})
    assert [action.name for action in declarations.actions] == ['x70_action']
    assert 'body_menu' not in declarations.paths
    declarations = fm_declarations.read([directory], target={'name': 'body-100', 'arch': 'aarch64'})
    assert [action.name for action in declarations.actions] == ['body_action']
    assert 'x70_menu' not in declarations.paths


def test_a_declaration_in_a_debug_only_source_is_refused(tmp_path, monkeypatch):
    directory = tmp_path / 'debugging'
    directory.mkdir()
    (directory / 'mod.json').write_text(json.dumps({
        'name': 'debugging', 'sources': ['main.c', 'probe.c'], 'debug_sources': ['probe.c']}))
    (directory / 'main.c').write_text('int nothing;\n')
    (directory / 'probe.c').write_text('FM_ACTION(probe, .label = "PROBE");\n')
    monkeypatch.setattr(fm_declarations, 'MODS', tmp_path)
    # Debug-only source selection remains supported for grandfathered packages.
    # Give this synthetic package its own ratchet, leaving the real one frozen.
    (tmp_path / 'ratchets').mkdir()
    (tmp_path / 'ratchets/build-layout.txt').write_text('debugging\n')
    monkeypatch.setattr(fm_declarations.build_mod, 'MODS', tmp_path)
    with pytest.raises(DeclarationError) as error:
        fm_declarations.read([directory], target={'name': 'x70-110'})
    assert 'debug-only source' in str(error.value)


def test_debug_only_component_has_declarations(tmp_path, monkeypatch):
    directory = tmp_path / 'lib/debugging'
    directory.mkdir(parents=True)
    (directory / 'lib.json').write_text(json.dumps({'layer': 'feature', 'debug_only': True}))
    (directory / 'main.c').write_text('FM_ACTION(probe, .label = "PROBE");\n')
    monkeypatch.setattr(fm_declarations, 'MODS', tmp_path)
    monkeypatch.setattr(fm_declarations.build_mod, 'MODS', tmp_path)
    monkeypatch.setattr(fm_declarations.build_mod, 'LIBS', tmp_path / 'lib')
    declarations = fm_declarations.read([directory], target={'name': 'x70-110'})
    assert [action.name for action in declarations.actions] == ['probe']


def test_actions_and_nodes_are_numbered(tmp_path):
    declarations = read(tmp_path, a=A, b=B)
    assert [(action.name, action.number, action.command) for action in declarations.actions] == [
        ('check', 0x3000, True), ('level', 0x3001, False), ('tone', 0x3002, False)]
    # A node's children are consecutive, and b_row is in a_page after MORE.
    assert [(node.path, node.number) for node in declarations.nodes] == [
        ('a_page', 0x3000), ('a_page.level', 0x3001), ('a_page.more', 0x3002), ('b_row', 0x3003),
        ('a_page.(link)', 0x3004), ('a_page.more.check', 0x3005), ('a_page.more.count', 0x3006)]
    assert [(root.path, anchor, place) for root, anchor, place in declarations.attachments] == [
        ('a_page', 'screen_setup', 'in')]


def test_menu_catalog_keeps_tree_owners_parents_and_stock_attachments(tmp_path):
    declarations = read(tmp_path, a=A, b=B)
    catalog = fm_declarations.menu_catalog(declarations)
    nodes = {node['name']: node for node in catalog['nodes']}

    assert nodes['a_page'] == dict(name='a_page', identity='a/a_page', owner='a', id=0x3000,
                                   kind='PAGE', label_text='A PAGE', parent=None, order=0,
                                   action='', target='')
    assert nodes['a_page.level']['label_text'] == 'LEVEL'
    assert nodes['a_page.level']['parent'] == 'a_page'
    assert nodes['b_row']['identity'] == 'b/b_row'
    assert nodes['b_row']['parent'] == 'a_page'
    assert catalog['attachments'] == [dict(root='a_page', anchor='screen_setup', place='in',
                                           order=0, record='')]


def test_one_attachment_cannot_list_fallback_places(tmp_path):
    with pytest.raises(DeclarationError, match='needs exactly one place'):
        read(tmp_path, b=B.replace('AFTER(a_page.more)', 'AFTER(a_page.more), IN(setup)'))


OCCURRENCE_TREE = """
FM_ACTION(strength, .label = "STRENGTH", .value = &strength);
FM_MENU(effect, PAGE("EFFECT", VALUE(strength)));
"""


def test_required_occurrence_absent_on_this_body_is_refused(tmp_path):
    with pytest.raises(DeclarationError, match=r'xe4-201.*missing required stock occurrence shooting\.noise_reduction'):
        read(tmp_path, target='xe4-201', feature=OCCURRENCE_TREE +
             'FM_MENU_ATTACH(effect, AFTER(shooting.noise_reduction));')


def test_optional_stock_occurrence_is_reported_on_each_body(tmp_path):
    source = OCCURRENCE_TREE + 'FM_MENU_ATTACH(effect, OPTIONAL(AFTER(raw_conversion.sharpness)));'
    present = read(tmp_path, target='x70-110', feature=source)
    absent = read(tmp_path, target='xe4-201', feature=source)

    assert [(root.path, anchor, place) for root, anchor, place in present.attachments] == [
        ('effect', 'raw_sharpness', 'after')]
    assert absent.nodes == []
    assert absent.attachments == []
    assert fm_declarations.occurrence_catalog(absent) == dict(
        schema=1, names={}, attachments=[
            dict(name='feature/effect', target='raw_conversion.sharpness',
                 place='after', optional=True, node=None)])


def test_optional_stock_placement_still_requires_a_known_occurrence_name(tmp_path):
    with pytest.raises(DeclarationError, match=r'attached to nothing known: raw_conversion\.spelling'):
        read(tmp_path, target='x70-110', feature=OCCURRENCE_TREE +
             'FM_MENU_ATTACH(effect, OPTIONAL(AFTER(raw_conversion.spelling)));')


def test_each_named_attachment_has_its_own_nodes_and_aliases(tmp_path):
    declarations = read(tmp_path, target='x70-110', feature=OCCURRENCE_TREE + """
FM_MENU_ATTACH(effect, AFTER(shooting.noise_reduction), NAME(shooting), ALIAS(old));
FM_MENU_ATTACH(effect, OPTIONAL(AFTER(raw_conversion.sharpness)), NAME(raw));
    """)
    roots = [root for root, _, _ in declarations.attachments]
    assert [root.path for root in roots] == ['effect__shooting', 'effect__raw']
    assert [root.children[0].action for root in roots] == ['strength', 'strength']
    assert roots[0].children[0].number != roots[1].children[0].number
    assert all(root.children[0].parent is root for root in roots)
    assert set(fm_declarations.projection_record_actions(declarations)) == {
        'effect__shooting__strength_item', 'effect__raw__strength_item',
    }
    catalog = fm_declarations.occurrence_catalog(declarations)
    assert catalog['names']['feature/shooting.strength']['aliases'] == ['feature/old.strength']
    assert catalog['names']['feature/shooting']['node'] != catalog['names']['feature/raw']['node']


def test_attachment_names_are_scoped_to_the_declaring_component(tmp_path):
    first = 'FM_MENU(first, INFO("ONE", info)); FM_MENU_ATTACH(first, IN(setup), NAME(shared));'
    second = 'FM_MENU(second, INFO("TWO", info)); FM_MENU_ATTACH(second, IN(setup), NAME(shared));'
    declarations = read(tmp_path, a=first.replace('; ', ';\n'), b=second.replace('; ', ';\n'))
    assert set(fm_declarations.occurrence_catalog(declarations)['names']) == {'a/shared', 'b/shared'}


def test_attachment_alias_cannot_name_two_occurrences(tmp_path):
    with pytest.raises(DeclarationError, match='ambiguous menu occurrence name feature/old'):
        read(tmp_path, target='x70-110', feature=OCCURRENCE_TREE + """
FM_MENU_ATTACH(effect, AFTER(shooting.noise_reduction), NAME(shooting), ALIAS(old));
FM_MENU_ATTACH(effect, AFTER(raw_conversion.sharpness), NAME(raw), ALIAS(old));
        """)


def test_ambiguous_stock_row_binding_is_refused(tmp_path, monkeypatch):
    stock = fm_declarations.mod_stock_occurrences
    facts = json.loads(stock.EXR2.read_text())
    rows = facts['firmwares']['x70-110']['rows']
    rows['shooting.sharpness']['key'] = rows['shooting.noise_reduction']['key']
    body = tmp_path / 'occurrences.json'
    body.write_text(json.dumps(facts))
    monkeypatch.setattr(stock, 'EXR2', body)

    with pytest.raises(DeclarationError, match=r'ambiguous stock occurrences shooting\.noise_reduction and shooting\.sharpness'):
        read(tmp_path, target='x70-110', feature=OCCURRENCE_TREE +
             'FM_MENU_ATTACH(effect, AFTER(shooting.noise_reduction));')


@pytest.mark.parametrize('other', ['shooting.noise_reduction', 'noise_reduction'])
def test_two_replacements_of_one_stock_occurrence_are_refused(tmp_path, other):
    with pytest.raises(DeclarationError, match=r'replaced twice'):
        read(tmp_path, target='x70-110', feature=OCCURRENCE_TREE + f"""
FM_MENU_ATTACH(effect, REPLACE(shooting.noise_reduction), NAME(first));
FM_MENU_ATTACH(effect, REPLACE({other}), NAME(second));
        """)


def a7_target(firmware, ordered=False):
    targets = fm_declarations.ROOT / 'decomp' / 'mods' / 'targets'
    location = targets / f'{firmware}.json'
    if not location.is_file():  # one target per hardware variant; both have the same menus
        location = targets / firmware / 'device-1' / f'{firmware}.json'
    target = json.loads(location.read_text())
    if ordered:
        target['menu_profile_mods'] = ['menu-order-xpp']
    return target


@pytest.mark.parametrize(('firmware', 'ordered', 'occurrence', 'profile', 'placement'), [
    ('xt20-211', False, 'shooting.noise_reduction', 'stock', 'XPP_MENU_SETUP_AFTER_KEY(0x20)'),
    ('xt20-211', True, 'raw_conversion.sharpness', 'menu_order', 'XPP_MENU_SETUP_AFTER_KEY(0x7)'),
    ('xe3-132', False, 'af_mf.face_eye_detection', 'stock', 'XPP_MENU_SETUP_AFTER_KEY(0x14)'),
    ('xe3-132', False, 'af_mf.af_c_custom_settings', 'stock', 'XPP_MENU_SETUP_AFTER_KEY(0x2b)'),
    ('x100f-212', False, 'shooting.custom_setting', 'iq_rows', '0'),
    ('x100f-212', True, 'shooting.custom_setting', 'iq_layout', '0'),
    ('xt3-511', False, 'shooting.noise_reduction', 'stock', 'XPP_MENU_SETUP_AFTER_KEY(0x31)'),
    ('xt30-201', False, 'shooting.noise_reduction', 'stock', 'XPP_MENU_SETUP_AFTER_KEY(0x31)'),
    ('xt3-511', False, 'movie.movie_mode', 'stock', 'XPP_MENU_SETUP_AFTER_KEY(0x6)'),
])
def test_a7_profiles_resolve_native_record_placements(tmp_path, firmware, ordered, occurrence, profile, placement):
    source = OCCURRENCE_TREE + f'FM_MENU_ATTACH(effect, AFTER({occurrence}), RECORD(effect_item));'
    declarations = read(tmp_path, target=a7_target(firmware, ordered), feature=source)
    header = fm_declarations.a7_placement_header(declarations)
    assert f'#define FM_A7_AFTER_effect_item {placement}\n' in header
    assert '#define FM_A7_RECORD_effect effect_item\n' in header
    if occurrence.startswith('movie.'):
        assert '#define FM_A7_LIST_effect_item XPP_MENU_SETUP_MOVIE\n' in header
    catalog = fm_declarations.occurrence_catalog(declarations)
    assert catalog['native_profile'] == profile
    assert catalog['attachments'][0]['target'] == occurrence
    assert catalog['native_records'][0]['record'] == 'effect_item'


def test_xt30_201_image_rows_come_from_its_stock_image_table():
    target = a7_target('xt30-201')
    facts = mod_stock_occurrences.read(target['firmware'], target['firmware_sha256'])
    profile, rows, _ = mod_stock_occurrences.read_a7(
        target['firmware'], target['firmware_sha256'], (), facts.names)
    assert profile == 'stock'
    expected = {
        'shooting.image_size': (0x56, 'image', 'after'),
        'shooting.image_quality': (0x58, 'image', 'after'),
        'shooting.film_simulation': (0x20, 'image', 'after'),
        'shooting.white_balance': (0x2F, 'image', 'after'),
        'shooting.dynamic_range': (0x24, 'image', 'after'),
        'shooting.highlight_tone': (0x2B, 'image', 'after'),
        'shooting.shadow_tone': (0x2D, 'image', 'after'),
        'shooting.color': (0x03, 'image', 'after'),
        'shooting.sharpness': (0x29, 'image', 'after'),
        'shooting.noise_reduction': (0x31, 'image', 'after'),
        'shooting.long_exposure_nr': (0x77, 'image', 'after'),
    }
    assert {name: (row.key, row.list_name, row.mode) for name, row in rows.items()} == expected


def test_a7_layout_resolves_the_stock_child_at_its_anchor(tmp_path):
    declarations = read(tmp_path, target=a7_target('x100f-212', True), layout="""
FM_MENU(effect, PAGE("EFFECT"));
FM_MENU_ATTACH(effect, AFTER(shooting.sharpness), RECORD(effect_page));
""")
    assert ('#define FM_A7_STOCK_CHILD_effect_page recmenu_sharpness_table' in
            fm_declarations.a7_placement_header(declarations))


def test_a7_declaration_discovery_uses_the_linked_package_sources():
    directory = fm_declarations.MODS / 'lib/custom-setting-extras/clarity'
    _, sources = fm_declarations.component_sources(directory, a7_target('xt3-511'))
    assert [source.name for source in sources] == ['bank_menu.c']


def test_a7_bank_reuses_only_its_native_image_record(tmp_path):
    shooting = OCCURRENCE_TREE + 'FM_MENU_ATTACH(effect, AFTER(shooting.noise_reduction), RECORD(effect_entry));'
    bank = """
FM_MENU(bank_effect, VALUE(strength));
FM_MENU_ATTACH(bank_effect, AFTER(custom_edit.noise_reduction), RECORD(effect_entry));
"""
    target = a7_target('xt3-511')
    declarations = read(tmp_path, target=target, feature=shooting, bank=bank)
    header = fm_declarations.a7_placement_header(declarations)
    assert '#define FM_A7_BANK_AFTER_effect_entry XPP_MENU_SETUP_AFTER_KEY(0xd)' in header
    assert fm_declarations.menu_records(declarations) == {'effect_entry': 'effect'}
    with pytest.raises(DeclarationError, match='bank occurrence needs its own placement of an image entry'):
        read(tmp_path, target=target, feature=shooting, bank=bank.replace('effect_entry', 'missing_entry'))


A7_ROWS = """
static int count(unsigned int item) { return 2; }
FM_ACTION(mode, .label = "MODE", .short_label = "MD", .value = &v, FM_CHOICES(c), .assign = FM_ASSIGN_Q);
FM_ACTION(preset, .label = "PRESET", .value = &v, .count = count, .option = o, .option_limit = 5);
FM_ACTION(wipe, .label = "CLEAR", .name = "clear_all", .run = r, .assign = FM_ASSIGN_FN);
FM_MENU(tools, PAGE("TOOLS", VALUE(mode), GROUP(look, "LOOK", VALUE(preset)), COMMAND(wipe),
    INFO(total, "FRAMES", total_text), ROWS(rows, row, LIMIT(2, 4))));
FM_MENU_ATTACH(tools, AFTER(shooting.noise_reduction));
FM_MENU(late, VALUE(mode));
FM_MENU_ATTACH(late, IN(tools), ORDER(1));
FM_MENU(movie_mode, VALUE(mode));
FM_MENU_ATTACH(movie_mode, IN(movie));
"""


def test_a7_rows_are_written_from_the_declarations(tmp_path):
    declarations = read(tmp_path, target=a7_target('xt30-201'), feature='static int v;\n'
                        'static const struct FM_ActionChoiceDeclaration c[] = {{"A", 0, 0, "a"}, {"B", 1, 0, "b"}};\n'
                        + A7_ROWS)
    files = dict(fm_declarations.projection_files(declarations))
    assert 'fm_projection_records.h' not in files
    header = files['fm_projection_a7_records.h']
    records = {match.group(1): match.group(0) for match in
               re.finditer(r'X70_MENU_ITEM\((\w+)_item, \w+\) = \{.*?^\};', header, re.S | re.M)}
    assert set(records) == {'movie_mode', 'tools', 'late', 'tools__mode', 'tools__look', 'tools__look__preset',
                            'tools__wipe', 'tools__total', 'tools__rows__row0', 'tools__rows__row1'}
    assert '.setup_after_key = XPP_MENU_SETUP_AFTER_KEY(0x31)' in records['tools']
    assert '.parent = &(const struct xpp_menu_list){FM_PROJECTION_LIST_movie}' in records['movie_mode']
    assert '#if defined(FM_PROJECTION_LIST_movie) && !defined(FM_PROJECTION_OMITS_movie_mode)' in header
    # A row attached to a mod's page goes where that page goes.
    assert 'FM_PROJECTION_OMITS_late' not in header
    assert '.parent_item = &tools_item' in records['tools__mode']
    assert '.choice_capacity = 2' in records['tools__mode'] and '.short_label = "MD"' in records['tools__mode']
    assert '.assignment_exclusions = XPP_MENU_EXCLUDE_FN,' in records['tools__mode']
    assert '.choice_capacity = 5' in records['tools__look__preset']
    assert '.heading = 1' in records['tools__look']
    assert '.fn_action_identity = X70_ACTION_CLEAR_ALL' in records['tools__wipe']
    assert 'FM_PROJECTION_COMPUTED(' in records['tools__rows__row1'] and ', 1u)' in records['tools__rows__row1']


def test_a7_list_name_of_a_setting_with_a_short_row_label(tmp_path):
    """A row under its heading may read COLOR. The camera's list of functions has no headings, so there the setting is
    named by its .short_label, where the target puts worded settings on buttons."""
    choices = 'static int v;\nstatic const struct FM_ActionChoiceDeclaration c[] = {{"A", 0}, {"B", 1}};\n'
    row = '.value = &v, FM_CHOICES(c)'
    records = _records(fm_declarations.a7_projection_header(read(tmp_path, target=a7_target('xt30-201'), feature=choices + f"""
FM_ACTION(color, .label = "COLOR", .short_label = "HALATION COLOR", {row}, .assign = FM_ASSIGN_FN);
FM_ACTION(shorter, .label = "ASPECT RATIO", .short_label = "ASPECT", {row}, .assign = FM_ASSIGN_FN);
FM_ACTION(unlisted, .label = "SIZE", .short_label = "GRAIN SIZE", {row});
FM_MENU(look, PAGE("LOOK", VALUE(color), VALUE(shorter), VALUE(unlisted)));
FM_MENU_ATTACH(look, IN(setup));
""")))
    named = re.search(r'#ifdef FM_BUTTONS_TAKE_WORDED_SETTINGS\n(.*?)#endif', records['look__color'], re.S)
    assert '.assignment_title_resource = XPP_MENU_TEXT_WORD(' in named.group(1), records['look__color']
    assert '.assignment_title_resource' not in records['look__shorter'] + records['look__unlisted']


def test_set_up_reset_reaches_every_value_of_the_tree_that_asks_for_it(tmp_path):
    source = """
FM_ACTION(mode, .label = "MODE", .value = &v, FM_CHOICES(c));
FM_ACTION(units, .label = "UNITS", .value = &v, FM_CHOICES(c));
FM_MENU(zone, PAGE("ZONE", VALUE(mode)));
FM_MENU_ATTACH(zone, IN(setup), ORDER(5), SET_UP_RESET);
FM_MENU(zone_units, VALUE(units));
FM_MENU_ATTACH(zone_units, IN(zone));
FM_MENU(controls, GROUP("CONTROLS", ROWS(rows, row, LIMIT(2, 4))));
FM_MENU_ATTACH(controls, IN(button_dial), SET_UP_RESET);
FM_MENU(hide, PAGE("HIDE", VALUE(mode)));
FM_MENU_ATTACH(hide, IN(setup));
"""
    choices = 'static int v;\nstatic const struct FM_ActionChoiceDeclaration c[] = {{"A", 0}, {"B", 1}};\n'
    declarations = read(tmp_path, target=a7_target('xt30-201'), feature=choices + source)
    records = _records(fm_declarations.a7_projection_header(declarations))
    asked = {name for name, record in records.items() if '.set_up_reset = 1,' in record}
    assert asked == {'zone', 'zone__mode', 'zone_units', 'controls__rows__row0', 'controls__rows__row1'}
    assert set(records) - asked == {'controls', 'hide', 'hide__mode'}
    # The EXR II records have no such field.
    assert 'set_up_reset' not in fm_declarations.projection_header(read(tmp_path, feature=choices + source))


@pytest.mark.parametrize('firmware', ('xt30-201', 'x70-110'))
def test_a_list_that_names_its_pages_has_one_record_for_each_row(tmp_path, firmware):
    feature = """
FM_ACTION(pick, .label = "PICK", .value = &v, .count = count, .option = o, .option_limit = 5);
FM_MENU(list, PAGE("LIST", VALUE(pick), ROWS(rows, row, LIMIT(3, 5, 2, %s))));
FM_MENU_ATTACH(list, IN(screen_setup));
"""
    target = a7_target(firmware) if firmware != 'x70-110' else {'name': firmware}
    declarations = read(tmp_path, target=target, feature=feature % '4')
    files = dict(fm_declarations.projection_files(declarations))
    header = files.get('fm_projection_a7_records.h') or files['fm_projection_records.h']
    found = set(re.findall(r'X70_MENU_ITEM\((list__rows\w*)_item', header))
    assert found == {'list__rows__row0', 'list__rows__row1', 'list__rows__row2_page', 'list__rows__page',
                     'list__rows__page_row0', 'list__rows__page_row1'}
    with pytest.raises(DeclarationError, match='does not have'):
        read(tmp_path, target=target, feature=feature % '8')


def test_an_a7_row_restores_the_exact_value_of_an_action_that_keeps_it(tmp_path):
    feature = """
static const struct FM_ActionChoiceDeclaration c[] = {{"A", 0}, {"B", 1}};
FM_ACTION(exact, .label = "EXACT", .value = &v, FM_CHOICES(c)%s);
FM_MENU(exact, VALUE(exact));
FM_MENU_ATTACH(exact, AFTER(shooting.noise_reduction));
"""
    declarations = read(tmp_path, target=a7_target('xt30-201'),
                        feature=feature % ', .checkpoint = keep, .restore = put_back')
    header = dict(fm_declarations.projection_files(declarations))['fm_projection_a7_records.h']
    assert '.dynamic_choices = &FM_Projection_restoredChoices,' in header
    with pytest.raises(DeclarationError, match='it needs both'):
        read(tmp_path, target=a7_target('xt30-201'), feature=feature % ', .checkpoint = keep')


def test_a7_fn_commands_without_a_row_get_a_record_of_their_own(tmp_path):
    declarations = read(tmp_path, target=a7_target('xt30-201'), feature='\n'.join((
        'static void toggle(uint32_t item) { (void)item; }',
        'FM_ACTION(peek, .name = "peek_saved", .label = "PEEK", .run = toggle, .assign = FM_ASSIGN_FN, .fn_after = 5);',
        'FM_ACTION(shown, .label = "SHOWN", .run = toggle, .assign = FM_ASSIGN_FN);',
        'FM_ACTION(ring_only, .label = "RING", .run = toggle, .assign = FM_ASSIGN_CONTROL);',
        'FM_MENU(shown, COMMAND(shown));', 'FM_MENU_ATTACH(shown, IN(setup));')))
    declarations.feature_keys['feature'] = 250
    header = dict(fm_declarations.projection_files(declarations))['fm_projection_a7_records.h']
    record = re.search(r'X70_MENU_ITEM\(peek_fn_item, COMMAND\) = \{.*?^\};', header, re.S | re.M).group(0)
    assert '.parent' not in record and '.activate' not in record
    assert '.fn_action_identity = X70_ACTION_PEEK_SAVED' in record and '.fn_after_key = XPP_MENU_FN_AFTER_X70(5),' in record
    assert '.context = FM_ACTION_peek,' in record
    assert 'return !fm_feature_hidden(250u);' in header
    assert header.count('X70_ACTION_SHOWN') == 1 and 'ring_only' not in header


@pytest.mark.parametrize(('declaration', 'message'), [
    ('FM_ACTION(any, .label = "ANY", .value = &v, .count = n, .option = o);', 'needs .option_limit'),
    ('FM_ACTION(any, .label = "A LABEL LONGER THAN THE ROW HOLDS", .value = &v, FM_CHOICES(c));', 'is longer'),
])
def test_a7_refuses_a_row_its_menu_cannot_hold(tmp_path, declaration, message):
    declarations = read(tmp_path, target=a7_target('xt30-201'), feature='static int v;\n'
                        'static const struct FM_ActionChoiceDeclaration c[] = {{"A", 0}, {"B", 1}};\n' + declaration
                        + '\nFM_MENU(any, VALUE(any));\nFM_MENU_ATTACH(any, IN(shooting));')
    with pytest.raises(DeclarationError, match=message):
        fm_declarations.projection_files(declarations)


def test_a7_stock_omission_never_emits_a_native_record(tmp_path):
    source = OCCURRENCE_TREE + 'FM_MENU_ATTACH(effect, OPTIONAL(AFTER(raw_conversion.sharpness)), RECORD(effect_item));'
    target = a7_target('x100f-212')
    declarations = read(tmp_path, target=target, feature=source)
    assert 'effect_item' not in fm_declarations.a7_placement_header(declarations)
    assert fm_declarations.occurrence_catalog(declarations)['attachments'][0]['node'] is None
    with pytest.raises(DeclarationError, match='missing required stock occurrence raw_conversion.sharpness'):
        read(tmp_path, target=target, feature=source.replace('OPTIONAL(AFTER(raw_conversion.sharpness))',
                                                             'AFTER(raw_conversion.sharpness)'))


def test_a_tree_takes_a_stock_rows_place(tmp_path):
    """REPLACE(anchor) puts the tree's root where a stock row is: its record
    belongs to the row's page at the row's key, and lib/menu replaces the row
    with it, as a hand-written record does."""
    declarations = read(tmp_path, a='''
static const struct FM_ActionChoiceDeclaration levels[] = {{"LOW", 0}, {"HIGH", 1}};
FM_ACTION(level, .label = "LEVEL", .value = &level, FM_CHOICES(levels));
FM_MENU(replacing, PAGE("REPLACING", VALUE(level)));
FM_MENU_ATTACH(replacing, REPLACE(dynamic_range));
''')
    assert [(root.path, anchor, place) for root, anchor, place in declarations.attachments] == [
        ('replacing', 'dynamic_range', 'replace')]
    menus = fm_declarations.menu_header(declarations)
    assert '    {0x3000, FM_STOCK_MENU_PLACE_DYNAMIC_RANGE, FM_MOD_MENU_REPLACE}, /* replacing */' in menus
    header = fm_declarations.projection_header(declarations)
    assert '#ifdef FM_PROJECTION_REPLACE_dynamic_range' in header
    record = header[header.index('X70_MENU_ITEM(replacing_item, '):]
    record = record[:record.index('};')]
    assert '.parent = FM_PROJECTION_REPLACE_PARENT_dynamic_range,' in record
    assert '.key = FM_PROJECTION_REPLACE_KEY_dynamic_range,' in record
    assert '.replace_stock = 1,' in record
    assert '.label = "REPLACING",' in record
    # Its declared children are rows of the page it replaces the row with.
    child = header[header.index('X70_MENU_ITEM(replacing__level_item, '):]
    child = child[:child.index('};')]
    assert '.parent_item = &replacing_item,' in child
    assert '.key = 1,' in child
    assert '.replace_stock' not in child
    keys = fm_declarations.projection_key_header(declarations)
    assert ('#define FM_PROJECTION_RECORD_KEY_replacing_item '
            'FM_PROJECTION_REPLACE_KEY_dynamic_range') in keys


CONDITIONAL = '''
#if FM_COLOR_CHROME_ROWS
FM_ACTION(row, .label = "ROW");
FM_MENU(row_menu, VALUE(row));
FM_MENU_ATTACH(row_menu, IN(setup));
#else
FM_ACTION(page_row, .label = "ROW");
FM_MENU(page, PAGE("PAGE", VALUE(page_row)));
FM_MENU_ATTACH(page, IN(setup));
#endif
'''


def test_a_declaration_under_a_conditional_is_read_per_the_flags_given(tmp_path):
    rows = read(tmp_path, flags=('-DFM_COLOR_CHROME_ROWS=1',), a=CONDITIONAL)
    assert [action.name for action in rows.actions] == ['row']
    assert [node.path for node in rows.nodes] == ['row_menu']
    page = read(tmp_path, flags=('-DFM_COLOR_CHROME_ROWS=0',), a=CONDITIONAL)
    assert [action.name for action in page.actions] == ['page_row']
    assert [node.path for node in page.nodes] == ['page', 'page.page_row']


def test_a_label_that_is_a_macro_is_read_as_the_preprocessor_expands_it(tmp_path):
    declarations = read(tmp_path, a='''
#define LEVEL_LABEL "LEVEL"
#define PAGE_LABEL "LEVEL PAGE"
FM_ACTION(level, .label = LEVEL_LABEL, .value = &level);
FM_MENU(m, PAGE(PAGE_LABEL, VALUE(level)));
FM_MENU_ATTACH(m, IN(setup));
''')
    assert [action.label for action in declarations.actions] == ['"LEVEL"']
    assert declarations.nodes[0].label == '"LEVEL PAGE"'


THREE_ROWS = '''
FM_ACTION(first, .label = "FIRST", .value = &first);
FM_ACTION(second, .label = "SECOND", .value = &second);
FM_ACTION(third, .label = "THIRD", .value = &third);
FM_MENU(first_row, VALUE(first));
FM_MENU(second_row, VALUE(second));
FM_MENU(third_row, VALUE(third));
'''


def test_order_orders_menus_in_a_stock_page(tmp_path):
    declarations = read(tmp_path, a=THREE_ROWS + '''
FM_MENU_ATTACH(first_row, IN(setup), ORDER(10));
FM_MENU_ATTACH(second_row, IN(setup), ORDER(5));
FM_MENU_ATTACH(third_row, IN(setup), ORDER(5));
''')
    assert [root.path for root, _, _ in declarations.attachments] == [
        'second_row', 'third_row', 'first_row']
    assert [(node.path, node.number) for node in declarations.nodes] == [
        ('second_row', 0x3000), ('third_row', 0x3001), ('first_row', 0x3002)]
    header = fm_declarations.projection_header(declarations)
    assert '.key = FM_PROJECTION_KEY_setup(0),' in header[header.index('X70_MENU_ITEM(second_row_item, '):]
    assert '.key = FM_PROJECTION_KEY_setup(1),' in header[header.index('X70_MENU_ITEM(third_row_item, '):]
    assert '.key = FM_PROJECTION_KEY_setup(2),' in header[header.index('X70_MENU_ITEM(first_row_item, '):]
    menus = fm_declarations.menu_header(declarations)
    second = menus.index('{0x3000, FM_STOCK_MENU_PLACE_SETUP, FM_MOD_MENU_IN}, /* second_row */')
    third = menus.index('{0x3001, FM_STOCK_MENU_PLACE_SETUP, FM_MOD_MENU_IN}, /* third_row */')
    first = menus.index('{0x3002, FM_STOCK_MENU_PLACE_SETUP, FM_MOD_MENU_IN}, /* first_row */')
    assert second < third < first


def test_the_records_are_written_in_node_order_and_counted(tmp_path):
    """FM_Projection_record finds a node's record by halving: every record,
    the build's and those mods write, is listed in the order of the node it
    stands for, whatever order the pages list them in, and a count summed
    under the same guards says how many the image holds."""
    declarations = read(tmp_path, a='''
static int one, two;
FM_ACTION(one, .label = "ONE", .value = &one);
FM_ACTION(two, .label = "TWO", .value = &two);
FM_MENU(page, PAGE("PAGE", VALUE(one), VALUE(two)));
FM_MENU_ATTACH(page, IN(setup));
''', b='''
static int three;
FM_ACTION(three, .label = "THREE", .value = &three);
FM_MENU(row, VALUE(three));
FM_MENU_ATTACH(row, IN(setup), RECORD(row_record));
FM_MENU(other, VALUE(three));
FM_MENU_ATTACH(other, IN(setup));
''')
    numbers = {f'{fm_declarations._record_symbol(node)}_item': node.number for node in declarations.nodes}
    numbers['row_record'] = next(node.number for node in declarations.nodes if node.path == 'row')
    header = fm_declarations.projection_header(declarations)
    table = header[header.index('FM_projectionRecords[]'):header.index('FM_projectionRecordCount')]
    listed = re.findall(r'&(\w+),', table)
    # The page lists its rows right after it, but they are numbered after
    # every attached root; the record a mod wrote has its node's place.
    assert listed == sorted(listed, key=numbers.__getitem__)
    assert listed[:3] == ['page_item', 'row_record', 'other_item']
    count = header[header.index('FM_projectionRecordCount'):]
    count = count[:count.index(';')]
    assert sum(int(n) for n in re.findall(r'\+ (\d+)', count)) == len(listed)
    # Each run of records keeps its mod's guard, and so does its share of the count.
    assert re.findall(r'#ifdef (\w+)', table) == re.findall(r'#ifdef (\w+)', count)


def test_a_tree_with_its_own_record_gets_none_from_the_build(tmp_path):
    declarations = read(tmp_path, a=THREE_ROWS + '''
FM_MENU_ATTACH(first_row, IN(setup));
FM_MENU_ATTACH(second_row, IN(setup), RECORD(second_row_record));
FM_MENU_ATTACH(third_row, IN(setup));
''')
    header = fm_declarations.projection_header(declarations)
    assert 'X70_MENU_ITEM(first_row_item, ' in header
    assert 'X70_MENU_ITEM(second_row_item, ' not in header
    assert 'extern const struct x70_menu_item second_row_record;' in header
    records = header[header.index('FM_projectionRecords[]'):]
    assert '&second_row_record,' in records
    # The tree still lists it where it is attached.
    menus = fm_declarations.menu_header(declarations)
    assert 'FM_STOCK_MENU_PLACE_SETUP, FM_MOD_MENU_IN}, /* second_row */' in menus


def test_rows_of_a_tree_with_its_own_record_name_theirs(tmp_path):
    source = '''
static int level;
FM_ACTION(level, .label = "LEVEL", .value = &level);
FM_MENU(own, PAGE("OWN", VALUE(level, RECORD(own_level_row))));
'''
    declarations = read(tmp_path, a=source + 'FM_MENU_ATTACH(own, IN(setup), RECORD(own_row));\n')
    header = fm_declarations.projection_header(declarations)
    assert 'X70_MENU_ITEM(own' not in header
    records = header[header.index('FM_projectionRecords[]'):]
    assert '&own_row,' in records and '&own_level_row,' in records
    with pytest.raises(DeclarationError, match='names a RECORD, but the build writes the records of own'):
        read(tmp_path, a=source + 'FM_MENU_ATTACH(own, IN(setup));\n')


def test_rows_reads_the_records_a_generated_list_macro_names(tmp_path):
    """A catalog's list macro separates its entries with `;`, so the records
    a build passes through it arrive in one argument of a ROWS."""
    declarations = read(tmp_path, a='''
#define LIST(X) X(one); X(two);
#define AS_RECORD(name) RECORD(name)
FM_MENU(own, PAGE("OWN", ROWS(C_count, C_node, LIST(AS_RECORD))));
FM_MENU_ATTACH(own, IN(setup), RECORD(own_row));
''')
    rows = next(node for node in declarations.nodes if node.kind == 'ROWS')
    assert rows.records == ('one', 'two')


def test_record_takes_one_name(tmp_path):
    with pytest.raises(fm_declarations.DeclarationError, match='RECORD takes the name of one record'):
        read(tmp_path, a=THREE_ROWS + '''
FM_MENU_ATTACH(first_row, IN(setup), RECORD(a, b));
FM_MENU_ATTACH(second_row, IN(setup));
FM_MENU_ATTACH(third_row, IN(setup));
''')


def test_order_orders_menus_after_one_stock_row(tmp_path):
    declarations = read(tmp_path, a=THREE_ROWS + '''
FM_MENU_ATTACH(first_row, AFTER(screen_setup), ORDER(10));
FM_MENU_ATTACH(second_row, AFTER(screen_setup), ORDER(5));
FM_MENU_ATTACH(third_row, AFTER(screen_setup), ORDER(5));
''')
    assert [(root.path, place) for root, _, place in declarations.attachments] == [
        ('second_row', 'after'), ('third_row', 'after'), ('first_row', 'after')]
    assert [(node.path, node.number) for node in declarations.nodes] == [
        ('second_row', 0x3000), ('third_row', 0x3001), ('first_row', 0x3002)]
    header = fm_declarations.projection_header(declarations)
    assert '.key = FM_PROJECTION_AFTER_KEY_screen_setup(0),' in header[header.index('X70_MENU_ITEM(second_row_item, '):]
    assert '.key = FM_PROJECTION_AFTER_KEY_screen_setup(1),' in header[header.index('X70_MENU_ITEM(third_row_item, '):]
    assert '.key = FM_PROJECTION_AFTER_KEY_screen_setup(2),' in header[header.index('X70_MENU_ITEM(first_row_item, '):]


def test_order_orders_menus_in_another_mods_page_and_group(tmp_path):
    declarations = read(tmp_path, a='''
FM_ACTION(base, .label = "BASE", .value = &base);
FM_ACTION(first, .label = "FIRST", .value = &first);
FM_ACTION(second, .label = "SECOND", .value = &second);
FM_ACTION(third, .label = "THIRD", .value = &third);
FM_MENU(first_row, VALUE(first));
FM_MENU(second_row, VALUE(second));
FM_MENU(third_row, VALUE(third));
FM_MENU(group_first, VALUE(first));
FM_MENU(group_second, VALUE(second));
FM_MENU(host,
    PAGE("HOST",
        VALUE(base),
        GROUP(group, "GROUP", VALUE(base))));
FM_MENU_ATTACH(host, IN(setup));
FM_MENU_ATTACH(first_row, IN(host), ORDER(10));
FM_MENU_ATTACH(second_row, IN(host), ORDER(5));
FM_MENU_ATTACH(third_row, IN(host), ORDER(7));
FM_MENU_ATTACH(group_second, IN(host.group), ORDER(3));
FM_MENU_ATTACH(group_first, IN(host.group), ORDER(4));
''')
    host = declarations.paths['host']
    group = declarations.paths['host.group']
    assert [child.path for child in host.children] == [
        'host.base', 'host.group', 'second_row', 'third_row', 'first_row']
    assert [child.path for child in group.children] == [
        'host.group.base', 'group_second', 'group_first']
    # A node's children are numbered consecutively in their display order.
    assert [node.path for node in declarations.nodes] == [
        'host', 'host.base', 'host.group', 'second_row', 'third_row', 'first_row',
        'host.group.base', 'group_second', 'group_first']
    header = fm_declarations.projection_header(declarations)
    # Groups are flattened: the group's rows take its place on the host page.
    for name, key in [('group_second', 3), ('group_first', 4),
                      ('second_row', 5), ('third_row', 7), ('first_row', 10)]:
        start = header.index(f'X70_MENU_ITEM({name}_item, ')
        assert f'.key = {key},' in header[start:header.index('};', start)]


def test_a_row_in_a_declared_page_takes_order_as_its_key(tmp_path):
    declarations = read(tmp_path, a='''
FM_ACTION(base, .label = "BASE", .value = &base);
FM_ACTION(moved, .label = "MOVED", .value = &moved);
FM_MENU(host, PAGE("HOST", VALUE(base)));
FM_MENU(moved_row, VALUE(moved));
FM_MENU_ATTACH(host, IN(setup));
FM_MENU_ATTACH(moved_row, IN(host), ORDER(8));
''')
    header = fm_declarations.projection_header(declarations)
    moved = header.index('X70_MENU_ITEM(moved_row_item, ')
    assert '.key = 8,' in header[moved:header.index('};', moved)]
    base = header.index('X70_MENU_ITEM(host__base_item, ')
    assert '.key = 1,' in header[base:header.index('};', base)]


def test_a_command_shows_its_own_text(tmp_path):
    declarations = read(tmp_path, a='''
FM_ACTION(start, .label = "START", .run = start);
FM_MENU(host, PAGE("HOST", COMMAND(start, TEXT(startText))));
FM_MENU_ATTACH(host, IN(setup));
''')
    header = fm_declarations.projection_header(declarations)
    start = header.index('X70_MENU_ITEM(host__start_item, ')
    body = header[start:header.index('};', start)]
    assert '.activate = FM_Projection_activate,' in body
    assert '.value_text = FM_Projection_valueText,' in body


def test_equal_order_keys_on_one_page_are_refused(tmp_path):
    declarations = read(tmp_path, a='''
FM_ACTION(first, .label = "FIRST", .value = &first);
FM_ACTION(second, .label = "SECOND", .value = &second);
FM_MENU(host, PAGE("HOST", VALUE(first)));
FM_MENU(second_row, VALUE(second));
FM_MENU_ATTACH(host, IN(setup));
FM_MENU_ATTACH(second_row, IN(host), ORDER(8));
''', b='''
FM_ACTION(third, .label = "THIRD", .value = &third);
FM_MENU(third_row, VALUE(third));
FM_MENU_ATTACH(third_row, IN(host), ORDER(8));
''')
    with pytest.raises(DeclarationError, match='two rows with key 8'):
        fm_declarations.projection_header(declarations)


def test_a_record_tree_links_a_stock_row_by_its_anchor(tmp_path):
    """A tree whose mod writes its records may list a stock row with
    LINK(anchor): the link's target is the anchor's id, and the record the
    build writes names that number for the provider to make an id of."""
    declarations = read(tmp_path, a='''
FM_MENU(own, PAGE("OWN", INFO(one, "ONE", A_countText), LINK(shadow_tone)));
FM_MENU_ATTACH(own, IN(screen_setup), RECORD(own_record));
''')
    link = next(node for node in declarations.nodes if node.kind == 'LINK')
    assert (link.target, link.anchor, link.anchor_id) == ('shadow_tone', 'shadow_tone', 0x010f)
    menus = fm_declarations.menu_header(declarations)
    assert (f'    {{0, {link.parent.number:#06x}, 0x0000, 0x010f, 0, FM_MenuKind_LINK}}, '
            f'/* {link.number:#06x} own.(link) */') in menus


def test_an_interface_menu_has_links_and_no_stock_records(tmp_path):
    declarations = read(tmp_path, a="""
FM_MENU(arrangement, PAGE("SHOOTING MENU",
    GROUP(exposure, "EXPOSURE", LINK(iso), LINK(missing_mod, OPTIONAL)),
    GROUP(movie, "MOVIE SETTING", LINK(movie))), INTERFACE);
""")
    assert declarations.attachments == []
    assert declarations.paths['arrangement'].parent is None
    exposure = declarations.paths['arrangement.exposure']
    assert [child.target for child in exposure.children] == ['iso']
    assert exposure.children[0].anchor == 'iso'
    assert declarations.paths['arrangement.movie'].children[0].target == 'movie'
    assert 'FM_MENU_arrangement' in fm_declarations.menu_header(declarations)
    assert fm_declarations.menu_records(declarations) == {}
    assert 'arrangement.exposure.link_iso' in declarations.paths
    assert 'arrangement.exposure.link_missing_mod' not in declarations.paths


def test_links_can_supply_a_label_for_their_placement(tmp_path):
    declarations = read(tmp_path, a="""
FM_MENU(arrangement, PAGE("SHOOTING MENU",
    LINK(scene_position, LABEL(Scene_label)),
    LINK(film_simulation_bkt, LABEL("FILM BKT"))), INTERFACE);
""")
    assert declarations.paths['arrangement.link_scene_position'].label_fn == 'Scene_label'
    assert declarations.paths['arrangement.link_film_simulation_bkt'].label == '"FILM BKT"'
    assert 'void Scene_label(struct FM_Text *out);' in fm_declarations.menu_header(declarations)


def test_interface_links_respect_the_target_feature_and_their_own_status(tmp_path):
    declarations = read(tmp_path, a=A, b=B, view="""
FM_MENU(arrangement, PAGE("SHOOTING MENU", LINK(b_row, STATUS(Layout_status))), INTERFACE);
FM_MENU(second_page, PAGE("SECOND", LINK(b_row)), INTERFACE);
""")
    declarations.feature_keys['b'] = 0x10001
    link = declarations.paths['arrangement.link_b_row']
    second = declarations.paths['second_page.link_b_row']
    header = fm_declarations.menu_header(declarations)
    assert 'const uint32_t FM_modMenuFeatureKeys[] = {\n    65537u,\n};' in header
    assert f'{link.number:#06x}, 1, Layout_status,' in header
    assert f'{second.number:#06x}, 1, 0,' in header
    assert 'FM_Menu_featureLinkStatus_' not in header
    assert 'FM_modMenuFeatureKeys' not in fm_declarations.projection_header(declarations)


def test_a_record_names_the_feature_of_the_mod_that_declared_it(tmp_path):
    """Without it, hiding a feature whose row replaces a stock row hides that stock row too."""
    declarations = read(tmp_path, tone="""
FM_ACTION(curve, .label = "TONE CURVE", .run = Curve_open);
FM_MENU(curve, COMMAND(curve));
FM_MENU_ATTACH(curve, REPLACE(highlight_tone));
""", plain="""
FM_ACTION(plain, .label = "PLAIN", .run = Plain_open);
FM_MENU(plain, COMMAND(plain));
FM_MENU_ATTACH(plain, IN(setup));
""")
    declarations.feature_keys['tone'] = 0x10001
    header = fm_declarations.projection_header(declarations)
    curve = header[header.index('X70_MENU_ITEM_OF_FEATURE(curve_item, COMMAND, 65537u)'):]
    assert '.replace_stock = 1,' in curve[:curve.index('};')]
    assert 'X70_MENU_ITEM(plain_item, COMMAND)' in header


def test_an_a7_record_names_the_feature_of_the_mod_that_declared_it(tmp_path):
    """HIDE FEATURES leaves the row out of stock's menu on X-Processor Pro and 4 too."""
    declarations = read(tmp_path, target=a7_target('xt30-201'), c=CONTROLS)
    assert 'OF_FEATURE' not in fm_declarations.a7_projection_header(declarations)
    owner = next(node.owner for node in declarations.nodes if node.owner)
    declarations.feature_keys[owner] = 0x10001
    header = fm_declarations.a7_projection_header(declarations)
    assert 'X70_MENU_ITEM_OF_FEATURE(controls_item, GROUP, 65537u)' in header
    assert 'X70_MENU_ITEM(' not in header


def test_projected_records_carry_their_declaring_features(tmp_path):
    """A record stock's menus hold must declare its mod's feature so lib/menu
    leaves it out while the feature is hidden, like a hand-written record."""
    declarations = read(tmp_path, a=A, b='''
FM_ACTION(tone, .label = "TONE", .value = &tone, FM_CHOICES(tones));
FM_MENU(b_row, VALUE(tone));
FM_MENU_ATTACH(b_row, IN(screen_setup));
''')
    declarations.feature_keys['a'] = 260
    header = fm_declarations.projection_header(declarations)
    assert 'X70_MENU_ITEM_OF_FEATURE(a_page_item, PAGE, 260u)' in header
    assert 'X70_MENU_ITEM_OF_FEATURE(a_page__level_item, VALUE, 260u)' in header
    # b has no feature: its row keeps X70_MENU_ITEM and is always shown.
    assert 'X70_MENU_ITEM(b_row_item, VALUE)' in header
    assert 'X70_MENU_ITEM_OF_FEATURE(b_row_item' not in header


def test_an_interface_menu_cannot_be_attached(tmp_path):
    with pytest.raises(DeclarationError, match='interface menu arrangement cannot be attached'):
        read(tmp_path, a="""
FM_MENU(arrangement, PAGE("SHOOTING MENU"), INTERFACE);
FM_MENU_ATTACH(arrangement, IN(setup));
""")


def test_shooting_arrangement_is_a_standalone_grouped_page(tmp_path):
    source = (fm_declarations.MODS / 'focalized-ui/shooting_menu.c').read_text()
    declarations = read(tmp_path, a=source, b='FM_ACTION(focalized_ae_bracket_step, .label = "STEP");')
    page = declarations.paths['focalized_shooting']
    assert declarations.attachments == []
    assert [(group.name, group.label) for group in page.children] == [
        ('drive_ae', '"AE BKT"'), ('drive_film', '"FILM SIMULATION BKT"'),
        ('drive_custom', '"CUSTOM SETTINGS BKT"'), ('drive_focus', '"FOCUS BKT"'),
        ('image_quality', '"IMAGE QUALITY"'),
        ('exposure', '"EXPOSURE"'),
        ('image_processing', '"IMAGE PROCESSING"'), ('image_effects', '"IMAGE EFFECTS"'),
        ('af_mf', '"AF/MF SETTING"'), ('lens', '"LENS SETTING"'),
        ('shooting', '"SHOOTING SETTING"'), ('flash', '"FLASH SETTING"'),
        ('movie', '"MOVIE SETTING"'),
    ]
    assert [child.target for child in declarations.paths['focalized_shooting.exposure'].children] == [
        'scene_position', 'iso', 'photometry',
    ]


def test_a_stock_row_link_outside_a_record_tree_is_refused(tmp_path):
    """Stock's own menus cannot draw a link, so the build refuses one in a
    tree whose records it writes itself, and says why."""
    with pytest.raises(DeclarationError) as error:
        read(tmp_path, a='''
FM_MENU(m, PAGE("M", LINK(shadow_tone)));
FM_MENU_ATTACH(m, IN(screen_setup));
''')
    assert "stock's own menus cannot draw a link" in str(error.value)


def test_a_link_names_a_stock_row_not_a_page(tmp_path):
    with pytest.raises(DeclarationError) as error:
        read(tmp_path, a='''
FM_MENU(m, PAGE("M", LINK(setup)));
FM_MENU_ATTACH(m, IN(setup), RECORD(m_record));
''')
    assert 'names a page or menu, not a stock row' in str(error.value)


def test_headers(tmp_path):
    declarations = read(tmp_path, a=A, b=B)
    actions = fm_declarations.action_header(declarations)
    assert '#define FM_ACTION_level 0x3001u' in actions
    assert '    &FM_actionDecl_check,\n    &FM_actionDecl_level,\n    &FM_actionDecl_tone,' in actions
    assert 'FM_modActionCount = 3;' in actions
    assert 'FM_modActionNames[] = {\n    "check",\n    "level",\n    "tone",\n};' in actions
    menus = fm_declarations.menu_header(declarations)
    assert '#define FM_MENU_a_page__more 0x3002u' in menus
    assert 'void A_countText(struct FM_Text *out);' in menus
    assert '    {"A PAGE", 0x0000, 0x3001, 0x0000, 4, FM_MenuKind_PAGE}, /* 0x3000 a_page */' in menus
    # A value shows its action's label; the link refers to b_row's number.
    assert '    {0, 0x3000, 0x0000, 0x3001, 0, FM_MenuKind_VALUE}, /* 0x3001 a_page.level */' in menus
    assert '    {0, 0x3000, 0x0000, 0x3003, 0, FM_MenuKind_LINK}, /* 0x3004 a_page.(link) */' in menus
    assert '    {0x3000, FM_STOCK_MENU_PLACE_SCREEN_SETUP, FM_MOD_MENU_IN}, /* a_page */' in menus
    assert '    {0x3006, A_countText, 0},' in menus


def test_qfn_binding_table_counts_assignable_actions_and_emits_placement(tmp_path):
    declarations = read(tmp_path, a='''
static const struct FM_ActionChoiceDeclaration values[] = {{"LOW", 0}, {"HIGH", 1}};
static void toggle(uint32_t item) { (void)item; }
FM_ACTION(raw_view, .name = "raw_view_saved", .label = "RAW VIEW", .run = toggle,
          .assign = FM_ASSIGN_FN | FM_ASSIGN_CONTROL, .fn_after = 5);
FM_ACTION(fn_setting, .label = "FN SETTING", .value = &fn_setting,
          FM_CHOICES(values), .assign = FM_ASSIGN_FN, .fn_after = 8);
FM_ACTION(q_and_fn, .label = "Q AND FN", .value = &q_and_fn,
          FM_CHOICES(values), .assign = FM_ASSIGN_Q | FM_ASSIGN_FN, .fn_after = 12);
FM_ACTION(q_only, .label = "Q ONLY", .value = &q_only,
          FM_CHOICES(values), .assign = FM_ASSIGN_Q);
''')
    assert [(action.name, action.command, action.fn_after) for action in declarations.actions] == [
        ('fn_setting', False, 8), ('q_and_fn', False, 12), ('q_only', False, 0), ('raw_view', True, 5)]
    header = fm_declarations.action_header(declarations)
    assert '#define FM_MOD_CONTROL_ACTION_COUNT 1u' in header
    assert '#define FM_MOD_CONTROL_ACTIONS(X) \\\n    X(raw_view, "raw_view_saved")' in header
    assert '#define FM_MOD_ASSIGNABLE_COUNT 4u' in header
    macro = header[header.index('#define FM_MOD_QFN_BINDINGS(COMMAND, FN_CHOICES, Q_CHOICES, QFN_CHOICES)'):
                   header.index('#ifdef FM_ACTION_TABLE')]
    assert macro == ('#define FM_MOD_QFN_BINDINGS(COMMAND, FN_CHOICES, Q_CHOICES, QFN_CHOICES) \\\n'
                     '    FN_CHOICES(fn_setting, FM_ACTION_fn_setting, 2, 2, 8) \\\n'
                     '    QFN_CHOICES(q_and_fn, FM_ACTION_q_and_fn, 3, 2, 12) \\\n'
                     '    Q_CHOICES(q_only, FM_ACTION_q_only, 1, 2, 0) \\\n'
                     '    COMMAND(raw_view, FM_ACTION_raw_view, 6, 5)\n\n')

    # Expand the emitted list under its real consumer macros to verify that
    # all Q/Fn entries survive generated C continuations with their arguments.
    generated = tmp_path / 'fm_action_declarations.h'
    generated.write_text(header)
    consumer = tmp_path / 'consume_fn_bindings.c'
    consumer.write_text('''
#include "fm_action_declarations.h"
#define COMMAND(name, number, assign, after) enum { command_##name = (number) + (assign) + (after) };
#define FN_CHOICES(name, number, assign, capacity, after) enum { fn_choices_##name = (number) + (assign) + (capacity) + (after) };
#define Q_CHOICES(name, number, assign, capacity, after) enum { q_choices_##name = (number) + (assign) + (capacity) + (after) };
#define QFN_CHOICES(name, number, assign, capacity, after) enum { qfn_choices_##name = (number) + (assign) + (capacity) + (after) };
FM_MOD_QFN_BINDINGS(COMMAND, FN_CHOICES, Q_CHOICES, QFN_CHOICES)
''')
    from tools.ctest.ninja import HostBuilder, HostObject
    checked = HostBuilder(fm_declarations.ROOT, build_root=tmp_path/'build').check_syntax(
        HostObject(consumer, flags=('-std=c11',), includes=(tmp_path,)))
    assert checked.is_file()


def test_assignment_catalog_uses_saved_names_masks_owners_and_stable_order(tmp_path):
    declarations = read(tmp_path,
        z='''
static const struct FM_ActionChoiceDeclaration values[] = {{"LOW", 0}, {"HIGH", 1}};
FM_ACTION(z_action, .label = "Z ACTION", .name = "saved_z", .value = &z_action,
          FM_CHOICES(values),
          .assign = FM_ASSIGN_Q | FM_ASSIGN_CONTROL);
FM_ACTION(unassigned, .label = "UNASSIGNED", .run = run_unassigned);
''',
        a='''
FM_ACTION(a_action, .label = "A ACTION", .run = run_a, .assign = FM_ASSIGN_FN);
''')

    assert fm_declarations.assignment_catalog(declarations) == {
        'schema': 1,
        'actions': [
            {'identifier': 'a_action', 'saved_name': 'a_action', 'assign': 2, 'owner': 'a'},
            {'identifier': 'z_action', 'saved_name': 'saved_z', 'assign': 5, 'owner': 'z'},
        ],
        'legacy_enrollments': [],
    }


def test_legacy_provider_markers_follow_selected_preprocessed_sources(tmp_path):
    declarations = read(tmp_path,
        provider='''
struct Provider { int binding; int action; };
static const struct Provider provider = {
    .binding = FM_READ_LEGACY_BINDING(RAW_VIEW),
    .action = FM_READ_LEGACY_ACTION(RAW_VIEW),
};
''')

    assert fm_declarations.assignment_catalog(declarations) == {
        'schema': 1,
        'actions': [],
        'legacy_enrollments': [
            {'identifier': 'RAW_VIEW', 'kind': 'action', 'owner': 'provider'},
            {'identifier': 'RAW_VIEW', 'kind': 'binding', 'owner': 'provider'},
        ],
    }


def test_qfn_enrollment_admits_only_its_actual_legacy_action_name(tmp_path):
    declarations = read(tmp_path, legacy_fn='''
#include "x70_qfn_enrollment.h"
X70_QFN_ACTION(SURROUND_VIEW, adapter, item, label, records, 5, FM_ASSIGN_FN);
''')

    assert fm_declarations.assignment_catalog(declarations) == {
        'schema': 1,
        'actions': [],
        'legacy_enrollments': [
            {'identifier': 'SURROUND_VIEW', 'kind': 'action', 'owner': 'legacy_fn'},
        ],
    }


def test_legacy_provider_macro_definitions_are_not_enrollments(tmp_path):
    """The enrollment header names its marker in a #define; only a use of
    the marker enrolls the source."""
    declarations = read(tmp_path, header='''
#define X70_QFN_ACTION(id, adapter, item, label, records, capacity, assignments) \
    FM_READ_LEGACY_ACTION(id)
X70_QFN_ACTION(REAL_ACTION, adapter, item, label, records, 5, FM_ASSIGN_FN);
''')

    assert fm_declarations.assignment_catalog(declarations) == {
        'schema': 1,
        'actions': [],
        'legacy_enrollments': [
            {'identifier': 'REAL_ACTION', 'kind': 'action', 'owner': 'header'},
        ],
    }


C = '''
static void Grid(const struct FM_MenuView *view) {}
FM_MENU_VIEW(Grid);
FM_MENU_VIEW(Cell);
FM_ACTION(pick, .label = "PICK", .value = &pick, FM_CHOICES(picks));
FM_MENU(files,
    PAGE("FILES", TEXT(C_filesText), DETAIL_VIEW(Grid),
        VALUE(pick, TEXT(C_pickText), ITEM_VIEW(Cell), STATUS(C_pickStatus)),
        ROWS(C_count, C_node, C_item),
        INFO(total, "TOTAL", C_totalText, STATUS(C_totalStatus))));
FM_MENU_ATTACH(files, IN(setup));
'''


def test_records_for_stocks_own_menus(tmp_path):
    """A page, value, command or text row attached IN a stock page or AFTER
    a stock row gets a lib/menu record; a page's groups are flattened and its
    links and computed rows are left out."""
    declarations = read(tmp_path, a=A, b=B, c='''
FM_ACTION(dated, .label = "DATE FOLDERS", .value = &dated, FM_CHOICES(on_off));
FM_ACTION(wipe, .label = "WIPE", .run = C_wipe);
FM_ACTION(early, .label = "EARLY", .value = &early, FM_CHOICES(on_off));
FM_ACTION(follow, .label = "FOLLOW", .value = &follow, FM_CHOICES(on_off));
FM_ACTION(step, .label = "STEP", .run = C_step);
FM_MENU(date_folders, VALUE(dated));
FM_MENU(wipe_row, COMMAND(wipe));
FM_MENU(early_row, VALUE(early));
FM_MENU(follow_row, VALUE(follow));
FM_MENU(fixture_page,
    PAGE("FIXTURE PAGE",
        VALUE(dated),
        GROUP(more, "MORE", COMMAND(step)),
        PAGE(nested, "NESTED PAGE", INFO(total, "TOTAL", C_totalText)),
        LINK(b_row),
        ROWS(C_count, C_node, C_item)));
FM_MENU_ATTACH(date_folders, IN(save_data));
FM_MENU_ATTACH(wipe_row, IN(save_data));
FM_MENU_ATTACH(early_row, IN(setup));
FM_MENU_ATTACH(follow_row, AFTER(screen_setup));
FM_MENU_ATTACH(fixture_page, IN(screen_setup));
''')
    header = fm_declarations.projection_header(declarations)
    assert header.count('X70_MENU_ITEM(') == 16

    def item(name):
        start = header.index(f'X70_MENU_ITEM({name}_item, ')
        end = header.find('X70_MENU_ITEM(', start + 1)
        guard = header.find('#endif', start)
        return header[start:end if 0 <= end < guard else guard]

    # LEVEL's two choices are counted from its array in the same source.
    assert [action.choices for action in declarations.actions if action.name == 'level'] == [2]

    # A PAGE gets its own page table, and its rows name that record as parent.
    assert 'static const struct x70_menu_page a_page_page = { "A PAGE" };' in header
    a_page = item('a_page')
    assert '.parent = FM_PROJECTION_PARENT_screen_setup,' in a_page
    assert '.key = FM_PROJECTION_KEY_screen_setup(0),' in a_page
    assert '.label = "A PAGE",' in a_page
    assert '.page = &a_page_page,' in a_page
    assert '.tree_node = FM_MENU_a_page,' in a_page
    a_level = item('a_page__level')
    assert '.parent_item = &a_page_item,' in a_level
    assert '.key = 1,' in a_level
    assert '.dynamic_choices = &FM_Projection_choices, .choice_capacity = 2,' in a_level
    assert '.tree_node = FM_MENU_a_page__level,' in a_level
    # A group with a label is a heading row, and its children follow in
    # its place.
    a_more = item('a_page__more')
    assert '.parent_item = &a_page_item,' in a_more
    assert '.key = 2,' in a_more
    assert '.label = "MORE",' in a_more and '.heading = 1,' in a_more
    assert '.tree_node = FM_MENU_a_page__more,' in a_more
    a_check = item('a_page__more__check')
    assert '.parent_item = &a_page_item,' in a_check
    assert '.key = 3,' in a_check
    assert '.activate = FM_Projection_activate,' in a_check
    a_count = item('a_page__more__count')
    assert '.parent_item = &a_page_item,' in a_count
    assert '.key = 4,' in a_count
    assert '.value_text = FM_Projection_valueText,' in a_count
    # B_ROW is attached after a_page.more, so the page lists it as a row.
    b_row = item('b_row')
    assert '.parent_item = &a_page_item,' in b_row
    assert '.key = 5,' in b_row
    assert '.tree_node = FM_MENU_b_row,' in b_row

    # Numbering is one sequence across the image, in attachment order.
    first = header[header.index('X70_MENU_ITEM(date_folders_item, '):]
    assert '.parent = FM_PROJECTION_PARENT_save_data,' in first
    assert '.key = FM_PROJECTION_KEY_save_data(2),' in first
    assert '.label = "DATE FOLDERS",' in first
    assert '.dynamic_choices = &FM_Projection_choices, .choice_capacity = 999,' in first
    assert '.tree_node = FM_MENU_date_folders,' in first
    early = header[header.index('X70_MENU_ITEM(early_row_item, '):]
    assert '.key = FM_PROJECTION_KEY_setup(4),' in early

    # A nested page is a row of its page and owns its own rows.
    assert 'static const struct x70_menu_page fixture_page_page = { "FIXTURE PAGE" };' in header
    assert 'static const struct x70_menu_page fixture_page__nested_page = { "NESTED PAGE" };' in header
    fixture = item('fixture_page')
    assert '.parent = FM_PROJECTION_PARENT_screen_setup,' in fixture
    assert '.key = FM_PROJECTION_KEY_screen_setup(1),' in fixture
    assert '.label = "FIXTURE PAGE",' in fixture
    assert '.page = &fixture_page_page,' in fixture
    fixture_value = item('fixture_page__dated')
    assert '.parent_item = &fixture_page_item,' in fixture_value
    assert '.key = 1,' in fixture_value
    fixture_step = item('fixture_page__more__step')
    assert '.parent_item = &fixture_page_item,' in fixture_step
    assert '.key = 3,' in fixture_step
    assert '.activate = FM_Projection_activate,' in fixture_step
    nested = item('fixture_page__nested')
    assert '.parent_item = &fixture_page_item,' in nested
    assert '.key = 4,' in nested
    assert '.page = &fixture_page__nested_page,' in nested
    nested_total = item('fixture_page__nested__total')
    assert '.parent_item = &fixture_page__nested_item,' in nested_total
    assert '.key = 1,' in nested_total
    assert '.value_text = FM_Projection_valueText,' in nested_total

    follow = header[header.index('X70_MENU_ITEM(follow_row_item, '):]
    assert '#ifdef FM_PROJECTION_AFTER_screen_setup' in follow
    assert '.parent = FM_PROJECTION_AFTER_PARENT_screen_setup,' in follow
    assert '.key = FM_PROJECTION_AFTER_KEY_screen_setup(5),' in follow
    assert '.after = FM_PROJECTION_AFTER_screen_setup,' in follow
    assert '.tree_node = FM_MENU_follow_row,' in follow
    second = header[header.index('X70_MENU_ITEM(wipe_row_item, '):]
    assert '.key = FM_PROJECTION_KEY_save_data(3),' in second
    assert '.activate = FM_Projection_activate,' in second
    assert all(f'    &{name}_item,' in header for name in
               ('a_page', 'a_page__level', 'a_page__more__check', 'a_page__more__count',
                'b_row', 'date_folders', 'early_row', 'fixture_page', 'fixture_page__dated',
                'fixture_page__more__step', 'fixture_page__nested',
                'fixture_page__nested__total', 'follow_row', 'wipe_row'))
    # Links and computed rows are left out.
    assert '(link)_item' not in header and '(rows)_item' not in header


def test_an_assigned_value_carries_q_and_fn_and_names_each_option(tmp_path):
    """A value that declares `.assign` gives stock's Q and Fn assignment what
    they read of a hand-written record: the row is Q-assignable and
    context-free, it shows a short label, and every option has a name Q and
    saved settings know it by. A value without `.assign` names its options
    too, so a saved setting keeps each option's own name."""
    declarations = read(tmp_path, a='''
static const struct FM_ActionChoiceDeclaration lines[] = {
    {"BLACK", 0, 0, "black"}, {"LINE", 1, 0, "line"},
};
static const struct FM_ActionChoiceDeclaration modes[] = {{"OFF", 0}, {"ON", 1}};
FM_ACTION(surround, .label = "SURROUND VIEW", .value = &surround,
          FM_CHOICES(lines), .assign = FM_ASSIGN_Q | FM_ASSIGN_FN,
          .short_label = "SURROUND");
FM_ACTION(plain, .label = "PLAIN", .value = &plain, FM_CHOICES(modes));
FM_MENU(surround, VALUE(surround));
FM_MENU(plain_row, VALUE(plain));
FM_MENU(shape, PAGE("SHAPE & ASPECT", VALUE(plain)));
FM_MENU_ATTACH(shape, IN(setup));
FM_MENU_ATTACH(surround, IN(shape), ORDER(3));
FM_MENU_ATTACH(plain_row, IN(setup));
''')
    assigned = next(action for action in declarations.actions if action.name == 'surround')
    assert (assigned.assign, assigned.short_label) == (3, '"SURROUND"')
    header = fm_declarations.projection_header(declarations)

    def item(name):
        start = header.index(f'X70_MENU_ITEM({name}_item, ')
        return header[start:header.index('};', start)]

    record = item('surround')
    assert '.q_assignable' not in record
    assert '.qtile_value' not in record
    assert '.q_context_free' not in record
    assert 'QFN_CHOICES(surround, FM_ACTION_surround, 3, 2, 0)' in fm_declarations.action_header(declarations)
    assert '.short_label = "SURROUND",' in record
    assert '.choice_name = FM_Projection_choiceName,' in record
    assert '.option_names = surround_option_names,' in record
    assert 'static const char *const surround_option_names[2] = {' in header
    assert '    "black",' in header and '    "line",' in header
    # A value that cannot be assigned still names its options; an option with
    # no name of its own is known by its caption.
    plain = item('plain_row')
    assert '.q_assignable' not in plain and '.q_context_free' not in plain
    assert '.choice_name = FM_Projection_choiceName,' in plain
    # Nothing else reads an option's identity of a row Q cannot have, so the
    # build writes no name table for it.
    assert '.option_names' not in plain and 'plain_row_option_names' not in header


def test_an_assigned_command_runs_from_its_fn_button(tmp_path):
    """A command that declares `.assign` gets an Fn button that applies it; it
    has no options, so it cannot be put on a Q tile."""
    declarations = read(tmp_path, a='''
FM_ACTION(go, .label = "GO", .run = Go_run, .assign = FM_ASSIGN_FN);
FM_MENU(go_row, COMMAND(go));
FM_MENU_ATTACH(go_row, IN(setup));
''')
    header = fm_declarations.projection_header(declarations)
    record = header[header.index('X70_MENU_ITEM(go_row_item, '):]
    record = record[:record.index('};')]
    assert '.activate = FM_Projection_activate,' in record
    assert '.fn_action' not in record
    assert 'COMMAND(go, FM_ACTION_go, 2, 0)' in fm_declarations.action_header(declarations)
    assert '.q_assignable' not in record
    with pytest.raises(DeclarationError) as error:
        read(tmp_path, b='''
FM_ACTION(go, .label = "GO", .run = Go_run, .assign = FM_ASSIGN_Q);
''')
    assert 'has no options for a Q tile' in str(error.value)
    with pytest.raises(DeclarationError) as error:
        read(tmp_path, c='FM_ACTION(go, .label = "GO", .assign = 8);\n')
    assert 'not FM_ASSIGN_Q, FM_ASSIGN_FN or FM_ASSIGN_CONTROL' in str(error.value)


@pytest.mark.parametrize('destinations', ('FM_ASSIGN_CONTROL', 'FM_ASSIGN_FN | FM_ASSIGN_CONTROL'))
def test_a_command_can_be_assigned_to_controls(tmp_path, destinations):
    declarations = read(tmp_path, a=f'FM_ACTION(go, .label = "GO", .run = Go_run, .assign = {destinations});\n')
    assert declarations.actions[0].assign == (4 if destinations == 'FM_ASSIGN_CONTROL' else 6)


def test_a_rows_with_limit_writes_a_record_for_each_place(tmp_path):
    """A ROWS with LIMIT reserves that many rows in stock's table, in the
    tree's order: one record for each place, each reading its row from the
    list when stock asks. A ROWS without LIMIT is still left out."""
    declarations = read(tmp_path, c='''
FM_ACTION(step, .label = "STEP", .run = C_step);
FM_MENU(rows_page,
    PAGE("ROWS PAGE",
        ROWS(C_count, C_node, C_item, LIMIT(3, 2)),
        COMMAND(step)));
FM_MENU_ATTACH(rows_page, IN(screen_setup));
''')
    rows = next(node for node in declarations.nodes if node.kind == 'ROWS')
    assert rows.limit == (3, 2, 0, None, 2)
    header = fm_declarations.projection_header(declarations)
    assert header.count('X70_MENU_ITEM(') == 5

    def item(name):
        start = header.index(f'X70_MENU_ITEM({name}_item, ')
        return header[start:header.index('};', start)]

    for place in range(3):
        record = item(f'rows_page__rows__row{place}')
        assert '.parent_item = &rows_page_item,' in record
        assert f'.key = {place + 1},' in record
        assert '.label_text = FM_Projection_labelText,' in record
        assert '.visible = FM_Projection_visible, .disabled = FM_Projection_disabled,' in record
        assert '.dynamic_choices = &FM_Projection_choices,' in record
        assert '.choice_capacity = 2,' in record
        assert '.value_text = FM_Projection_valueText,' in record
        assert '.activate = FM_Projection_activate,' in record
        assert f'.context = {place + 1},' in record
        assert f'.tree_node = {rows.number:#06x}u,' in record
        assert f'    &rows_page__rows__row{place}_item,' in header
        # One popup is open at a time: the rows share the first one's choice storage.
        assert ('.choice_values = &rows_page__rows__row0_item,' in record) == bool(place)
    # The row after the list takes the place past the room the list reserves.
    step = item('rows_page__step')
    assert '.key = 4,' in step
    assert '.activate = FM_Projection_activate,' in step

    # Without LIMIT the list has no place in stock's table.
    limited = read(tmp_path, d='''
FM_MENU(plain,
    PAGE("PLAIN", ROWS(C_count, C_node, C_item)));
FM_MENU_ATTACH(plain, IN(screen_setup));
''')
    assert next(node for node in limited.nodes if node.kind == 'ROWS').limit is None
    assert 'rows__row' not in fm_declarations.projection_header(limited)


CONTROLS = """
FM_MENU(controls, GROUP("Unlocked Controls", ROWS(C_count, C_node, C_item, C_parent, LIMIT(2, 9, 3))));
FM_MENU_ATTACH(controls, IN(button_dial));
FM_ACTION(step, .label = "STEP", .run = C_step);
FM_MENU(last, COMMAND(step));
FM_MENU_ATTACH(last, IN(button_dial));
"""


def _records(header):
    return {match.group(1): match.group(0) for match in
            re.finditer(r'X70_MENU_ITEM\((\w+)_item, \w+\) = \{.*?^\};', header, re.S | re.M)}


def test_an_exr2_list_without_values_has_one_record_for_each_row(tmp_path):
    source = CONTROLS.replace('LIMIT(2, 9, 3)', 'LIMIT(2, 1, 3)')
    assert source != CONTROLS
    records = _records(fm_declarations.projection_header(read(tmp_path, c=source)))
    base = 'controls__rows__'
    assert list(records) == ['controls', base + 'page', *(f'{base}page_row{row}' for row in range(3)),
                             base + 'row0_page', base + 'row1_page', 'last']
    for place in range(2):
        record = records[f'{base}row{place}_page']
        assert f'.open_page = &{base}page_item,' in record and '.activate = FM_Projection_activate,' in record


def test_the_pages_of_a_computed_list_share_one_page(tmp_path):
    declarations = read(tmp_path, c=CONTROLS)
    rows = next(node for node in declarations.nodes if node.kind == 'ROWS')
    assert rows.limit == (2, 9, 3, None, 9)
    header = fm_declarations.projection_header(declarations)
    records = _records(header)
    base = 'controls__rows__'
    # A group attached to a stock page lists its heading and rows there.
    assert list(records) == ['controls', base + 'page', *(f'{base}page_row{row}' for row in range(3)),
                             base + 'row0', base + 'row0_page', base + 'row1', base + 'row1_page', 'last']
    placed = [name for name in records if '.parent = FM_PROJECTION_PARENT_button_dial,' in records[name]]
    assert [f'.key = FM_PROJECTION_KEY_button_dial({index}),' in records[name]
            for index, name in enumerate(placed)] == [True] * 6
    assert '.label = "UNLOCKED CONTROLS"' in records['controls'] and '.heading = 1' in records['controls']

    page = records[base + 'page']
    assert '.parent' not in page and '.key' not in page
    assert '.title_text = FM_Projection_pageTitle' in header
    for place in range(2):
        value, opener = records[f'{base}row{place}'], records[f'{base}row{place}_page']
        for record in (value, opener):
            assert f'.context = {place + 1},' in record and f'.tree_node = {rows.number:#06x}u,' in record
        assert f'.open_page = &{base}page_item,' in opener and '.dynamic_choices' not in opener
        assert '.choice_capacity = 9,' in value and '.open_page' not in value
    for place in range(3):
        record = records[f'{base}page_row{place}']
        assert f'.parent_item = &{base}page_item,' in record and f'.key = {place + 1},' in record
        assert f'.context = FM_PROJECTION_PAGE_ROW({place}),' in record
        assert (f'.choice_values = &{base}page_row0_item,' in record) == bool(place)
    keys = fm_declarations.projection_key_header(declarations)
    assert f'KEY_{base}page_item' not in keys and f'KEY_{base}row1_page_item FM_PROJECTION_KEY_button_dial(4)' in keys

    # Zero page rows: no row of the list is a page, and none is reserved.
    header = fm_declarations.projection_header(read(tmp_path, d=CONTROLS.replace('9, 3', '9, 0')))
    assert list(_records(header)) == ['controls', base + 'row0', base + 'row1', 'last']


def test_a7_computed_rows_choose_and_open_the_shared_page(tmp_path):
    declarations = read(tmp_path, target=a7_target('xt30-201'), c=CONTROLS)
    rows = next(node for node in declarations.nodes if node.kind == 'ROWS')
    header = fm_declarations.a7_projection_header(declarations)
    records = _records(header)
    base = 'controls__rows__'
    assert set(records) == {'controls', 'last', base + 'page', *(f'{base}page_row{row}' for row in range(3)),
                            base + 'row0', base + 'row0_page', base + 'row1', base + 'row1_page'}
    # A value opens a chooser of the options LIMIT reserves, and is not a Fn or Q function.
    value = records[base + 'row1']
    assert '.dynamic_choices = &FM_Projection_computedChoices,' in value and '.choice_capacity = 9,' in value
    assert '.assignment_exclusions = XPP_MENU_EXCLUDE_FN | XPP_MENU_EXCLUDE_Q,' in value
    assert '.activate = FM_Projection_activate,' in value
    opener = records[base + 'row1_page']
    assert f'.open_page = &{base}page_item,' in opener and '.dynamic_choices' not in opener
    for record in (value, opener):
        assert f'.context = FM_PROJECTION_COMPUTED({rows.number:#06x}u, 1u),' in record
    assert '.parent' not in records[base + 'page']
    assert (f'.context = FM_PROJECTION_PAGE_ROW({rows.number:#06x}u, 2u),' in records[base + 'page_row2']
            and f'.parent_item = &{base}page_item,' in records[base + 'page_row2'])
    keys = [int(re.search(r'\.key = (\w+),', records[name]).group(1), 0)
            for name in ('controls', base + 'row0', base + 'row0_page', base + 'row1', base + 'row1_page', 'last')]
    assert keys == list(range(0x200, 0x206))
    # One popup is open at a time, so rows with as many options share the first one's choice storage.
    assert '.choice_values' not in records[base + 'row0'] and '.choice_values' not in records[base + 'page_row0']
    assert f'.choice_values = &{base}row0_item,' in value
    for row in (1, 2):
        assert f'.choice_values = &{base}page_row0_item,' in records[f'{base}page_row{row}']


def test_a7_page_rows_with_fewer_options_share_their_own_storage(tmp_path):
    """The first row of the shared page may offer more options than the others."""
    declarations = read(tmp_path, target=a7_target('xt30-201'), c=CONTROLS.replace('9, 3', '9, 3, 1, 4'))
    records = _records(fm_declarations.a7_projection_header(declarations))
    base = 'controls__rows__'
    # Place 0 opens a page, so place 1 is the first with a value.
    assert '.choice_values' not in records[base + 'row1']
    assert '.choice_values' not in records[base + 'page_row0'] and '.choice_values' not in records[base + 'page_row1']
    assert '.choice_capacity = 9,' in records[base + 'page_row0']
    assert '.choice_capacity = 4,' in records[base + 'page_row1']
    assert f'.choice_values = &{base}page_row1_item,' in records[base + 'page_row2']


def test_page_rows_may_offer_more_options_only_with_their_own_storage(tmp_path):
    source = CONTROLS.replace('9, 3', '9, 3, 1, 12')
    records = _records(fm_declarations.a7_projection_header(read(tmp_path, target=a7_target('xt30-201'), c=source)))
    assert '.choice_capacity = 12,' in records['controls__rows__page_row1']
    with pytest.raises(DeclarationError, match='more options than its first'):
        fm_declarations.projection_header(read(tmp_path, d=source))


def test_a_group_cannot_replace_a_stock_row(tmp_path):
    declarations = read(tmp_path, c='''
FM_MENU(controls, GROUP("CONTROLS", ROWS(C_count, C_node, LIMIT(2, 9))));
FM_MENU_ATTACH(controls, REPLACE(dynamic_range));
''')
    with pytest.raises(DeclarationError, match='is a group, which cannot take one row'):
        fm_declarations.projection_header(declarations)


def test_a_rows_names_the_mods_own_records_for_its_places(tmp_path):
    """A tree whose mod writes the records itself names the record of each
    computed place on its ROWS, in place order: the build writes none for the
    list, and a tool that knows rows by record finds the computed row through
    the list's id and the place plus one."""
    declarations = read(tmp_path, c='''
FM_ACTION(step, .label = "STEP", .run = C_step);
FM_MENU(own,
    PAGE("OWN",
        ROWS(C_count, C_node, C_item, RECORD(row_0), RECORD(row_1))));
FM_MENU_ATTACH(own, IN(screen_setup), RECORD(own_row));
''')
    header = fm_declarations.projection_header(declarations)
    assert 'extern const struct x70_menu_item own_row;' in header
    assert 'extern const struct x70_menu_item row_0;' in header
    assert 'extern const struct x70_menu_item row_1;' in header
    records = header[header.index('FM_projectionRecords[]'):]
    assert records.index('&own_row,') < records.index('&row_0,') < records.index('&row_1,')
    assert '__rows__row0_item' not in header
    menu = fm_declarations.menu_header(declarations)
    rows = next(node for node in declarations.nodes if node.kind == 'ROWS')
    assert f'#define FM_MENU_own__rows {rows.number:#06x}u' in menu

    # A tree the build writes the records of has no place for a mod's.
    with pytest.raises(DeclarationError) as error:
        read(tmp_path, d='''
FM_MENU(plain,
    PAGE("PLAIN", ROWS(C_count, C_node, C_item, RECORD(row_0))));
FM_MENU_ATTACH(plain, IN(screen_setup));
''')
    assert 'the build writes the records of plain' in str(error.value)
    # Nor does a list name more records than its LIMIT reserves rows.
    with pytest.raises(DeclarationError) as error:
        read(tmp_path, e='''
FM_MENU(own,
    PAGE("OWN", ROWS(C_count, C_node, C_item, RECORD(row_0), RECORD(row_1),
                    LIMIT(1, 2))));
FM_MENU_ATTACH(own, IN(screen_setup), RECORD(own_row));
''')
    assert 'more than the 1 rows' in str(error.value)


def test_a_pages_capacity_counts_each_place_its_list_reserves(tmp_path):
    """A declared page's capacity is the rows stock's table holds for it: one
    for each declared child and one for each place a computed list reserves,
    so LIMIT's rows are part of the page's capacity."""
    declarations = read(tmp_path, c='''
FM_ACTION(step, .label = "STEP", .run = C_step);
FM_MENU(rows_page,
    PAGE("ROWS PAGE",
        COMMAND(step),
        ROWS(C_count, C_node, C_item, LIMIT(4, 2))));
FM_MENU_ATTACH(rows_page, IN(screen_setup));
''')
    header = fm_declarations.projection_header(declarations)
    assert 'X70_MENU_ITEM(rows_page_item, ' in header
    # Four reserved places and the declared command are five rows of the page.
    assert header.count('.parent_item = &rows_page_item,') == 5


def test_only_previewing_values_stage_and_all_options_can_show_action_artwork(tmp_path):
    """A record is given the staging fields only when its action declares a
    preview; fixed and computed options both read artwork from the provider."""
    declarations = read(tmp_path, a='''
static const struct FM_ActionChoiceDeclaration levels[] = {{"LOW", 0}, {"HIGH", 1}};
FM_ACTION(level, .label = "LEVEL", .value = &level, FM_CHOICES(levels));
FM_ACTION(film, .label = "FILM",
    .read = A_read, .write = A_write,
    .count = A_count, .option = A_option,
    .preview = A_preview, .preview_end = A_previewEnd);
FM_MENU(page, PAGE("PAGE", VALUE(level), VALUE(film)));
FM_MENU_ATTACH(page, IN(screen_setup));
''')
    film = next(action for action in declarations.actions if action.name == 'film')
    level = next(action for action in declarations.actions if action.name == 'level')
    assert (film.preview, film.options) == (True, True)
    assert (level.preview, level.options) == (False, False)
    header = fm_declarations.projection_header(declarations)

    def item(name):
        start = header.index(f'X70_MENU_ITEM({name}_item, ')
        return header[start:header.index('};', start)]

    computed = item('page__film')
    assert '.staged_changed = FM_Projection_staged, ' \
           '.staged_discarded = FM_Projection_discarded,' in computed
    assert '.choice_resource_fn = FM_Projection_choiceResource,' in computed
    fixed = item('page__level')
    assert 'FM_Projection_staged' not in fixed
    assert '.choice_resource_fn = FM_Projection_choiceResource,' in fixed
    assert '.icon_resource_fn = FM_Projection_iconResource,' in fixed


def test_a_computed_option_list_reserves_the_declared_limit(tmp_path):
    """A computed list reserves the maximum unless the action says the most
    options it ever lists. The limit is a constant expression, expanded by the
    preprocessor before the build reads it."""
    declarations = read(tmp_path, a='''
#define SLOTS 7
FM_ACTION(uncapped, .label = "UNCAP", .read = A_read, .write = A_write,
    .count = A_count, .option = A_option);
FM_ACTION(capped, .label = "CAP", .read = A_read, .write = A_write,
    .count = A_count, .option = A_option, .option_limit = SLOTS + 1);
FM_ACTION(folded, .label = "FOLD", .read = A_read, .write = A_write,
    .count = A_count, .option = A_option, .option_limit = (3 - 1) * 4);
FM_MENU(page, PAGE("PAGE", VALUE(uncapped), VALUE(capped), VALUE(folded)));
FM_MENU_ATTACH(page, IN(screen_setup));
''')
    assert {action.name: action.option_limit for action in declarations.actions} == {
        'uncapped': None, 'capped': 8, 'folded': 8}
    header = fm_declarations.projection_header(declarations)

    def capacity(name):
        start = header.index(f'X70_MENU_ITEM({name}_item, ')
        item = header[start:header.index('};', start)]
        return int(re.search(r'\.choice_capacity = (\d+),', item).group(1))

    assert (capacity('page__uncapped'), capacity('page__capped'),
            capacity('page__folded')) == (999, 8, 8)


def test_a_source_that_refuses_the_body_is_left_to_the_compile(tmp_path):
    """An image build learns which mod to leave out from the compile, so the
    #error that says so does not stop the generator. A real mistake does."""
    refused = 'FM_ACTION(row, .label = "ROW", .command = A_run);\n#error "ROW: not on this body"\n'
    assert [action.name for action in read(tmp_path, a=refused).actions] == ['row']
    with pytest.raises(fm_declarations.DeclarationError, match='refused the source'):
        read(tmp_path, a=refused + '#if\n#endif\n')


def test_rows_status_and_views(tmp_path):
    declarations = read(tmp_path, c=C)
    assert declarations.views == ['Cell', 'Grid']
    assert [(node.path, node.kind, node.number) for node in declarations.nodes] == [
        ('files', 'PAGE', 0x3000), ('files.pick', 'VALUE', 0x3001),
        ('files.(rows)', 'ROWS', 0x3002), ('files.total', 'INFO', 0x3003)]
    menus = fm_declarations.menu_header(declarations)
    assert '#define FM_VIEW_Cell 1u' in menus and '#define FM_VIEW_Grid 2u' in menus
    assert '#define FM_MENU_files__total 0x3003u' in menus and '(rows)' not in menus.split('#ifdef')[0]
    # A mod's own record for a computed row names the list in .tree_node.
    assert '#define FM_MENU_files__rows 0x3002u' in menus
    assert 'void C_filesText(struct FM_Text *out);' in menus
    assert 'void C_pickText(struct FM_Text *out);' in menus
    assert '    {0x3000, C_filesText, 0},' in menus
    assert '    {0x3001, C_pickText, 0},' in menus
    assert '    {0, 0x3000, 0x0000, 0x0000, 0, FM_MOD_MENU_ROWS}, /* 0x3002 files.(rows) */' in menus
    assert 'int C_count(uint32_t parent);' in menus
    assert 'uint32_t C_item(uint32_t parent, int index);' in menus
    assert '    {0x3002, C_count, C_node, C_item, 0},' in menus
    assert ('    {0x3001, 0, C_pickStatus, 0, 0, 0}, /* files.pick */\n'
            '    {0x3003, 0, C_totalStatus, 0, 0, 0}, /* files.total */') in menus
    assert '    {0x3000, 0, 2},\n    {0x3001, 1, 0},' in menus
    assert '    &FM_view_Cell,\n    &FM_view_Grid,' in menus
    assert 'FM_menuViewCount = 2;' in menus

    header = fm_declarations.projection_header(declarations)
    start = header.index('X70_MENU_ITEM(files_item, ')
    files = header[start:header.index('#endif', start)]
    assert '.page = &files_page,' in files
    assert '.value_text = FM_Projection_valueText,' in files
    start = header.index('X70_MENU_ITEM(files__pick_item, ')
    pick = header[start:header.index('X70_MENU_ITEM(', start + 1)]
    assert '.dynamic_choices = &FM_Projection_choices,' in pick
    assert '.value_text = FM_Projection_valueText,' in pick


def test_a_page_names_what_it_runs_when_entered_and_left(tmp_path):
    declarations = read(tmp_path, a='''
FM_ACTION(x, .label = "X");
FM_MENU(page, PAGE("PAGE", ENTER(P_enter), LEAVE(P_leave), STATUS(P_now), VALUE(x)));
FM_MENU(quiet, PAGE("QUIET", ENTER(P_enterOnly)));
FM_MENU_ATTACH(page, IN(setup));
FM_MENU_ATTACH(quiet, IN(setup));
''')
    menus = fm_declarations.menu_header(declarations)
    assert 'void P_enter(void);\nvoid P_enterOnly(void);\nvoid P_leave(void);' in menus
    assert '    {0x3000, 0, P_now, P_enter, P_leave, 0}, /* page */' in menus
    assert '    {0x3001, 0, 0, P_enterOnly, 0, 0}, /* quiet */' in menus
    assert 'FM_modMenuHookCount = 2;' in menus


def test_a_node_names_the_function_that_writes_its_icon(tmp_path):
    declarations = read(tmp_path, a='''
FM_ACTION(x, .label = "X");
FM_MENU(page, PAGE("PAGE", ICON(P_icon), VALUE(x, ICON(P_state))));
FM_MENU_ATTACH(page, IN(setup));
''')
    menus = fm_declarations.menu_header(declarations)
    assert 'void P_icon(struct FM_Icon *out);' in menus
    assert 'void P_state(struct FM_Icon *out);' in menus
    assert '    {0x3000, 0, 0, 0, 0, P_icon}, /* page */' in menus
    assert '    {0x3001, 0, 0, 0, 0, P_state}, /* page.x */' in menus
    assert 'FM_modMenuHookCount = 2;' in menus
    header = fm_declarations.projection_header(declarations)
    start = header.index('X70_MENU_ITEM(page_item, ')
    page = header[start:header.index('#endif', start)]
    assert '.icon_resource_fn = page_icon,' in page
    start = header.index('X70_MENU_ITEM(page__x_item, ')
    value = header[start:header.index('};', start)]
    assert '.icon_resource_fn = page__x_icon,' in value
    # lib/menu asks for the icon while it builds its tables, before the tree
    # can be read: each record asks the node's own function.
    assert ('static unsigned int page_icon(const struct x70_menu_item *item)\n'
            '{\n    struct FM_Icon icon = {0};\n    (void)item;\n'
            '    P_icon(&icon);\n    return icon.value;\n}') in header
    assert '    P_state(&icon);' in header


def test_a_page_without_enter_and_leave_writes_no_call(tmp_path):
    declarations = read(tmp_path, a=A, b=B)
    assert 'FM_modMenuHookCount = 0;' in fm_declarations.menu_header(declarations)


def test_fujimod_page_sizes_option_storage_from_projected_actions(tmp_path):
    declarations = read(tmp_path, a='''
static const struct FM_ActionChoiceDeclaration levels[] = {{"LOW", 0}, {"HIGH", 1}};
FM_ACTION(level, .label = "LEVEL", .value = &level, FM_CHOICES(levels));
FM_ACTION(amount, .label = "AMOUNT", .count = count, .option = option, .option_limit = 14);
FM_ACTION(clear, .label = "CLEAR", .run = clear);
FM_ACTION(other, .label = "OTHER", .value = &value, FM_CHOICES(external));
FM_MENU(fujimod_page, PAGE("FUJIMOD", VALUE(level), COMMAND(clear)));
FM_MENU_ATTACH(fujimod_page, IN(shooting));
FM_MENU(group, PAGE("TOOLS", VALUE(amount), VALUE(other)));
FM_MENU_ATTACH(group, IN(fujimod_page));
''')
    header = fm_declarations.menu_header(declarations)
    assert '#define FM_MENU_fujimod_page_rows 4u' in header
    assert '#define FM_MENU_fujimod_page_options 17u' in header
    assert '#define FM_MENU_fujimod_page_unbounded 1u' in header


def test_no_declarations_still_writes_tables(tmp_path):
    declarations = read(tmp_path, a='int nothing;\n')
    assert 'FM_modActionCount = 0;' in fm_declarations.action_header(declarations)
    assert 'FM_modMenuNodeCount = 0;' in fm_declarations.menu_header(declarations)


@pytest.mark.parametrize('source, message', [
    (A + 'FM_ACTION(level, .label = "AGAIN");\n', 'action level is also declared'),
    ('FM_MENU(m, VALUE(missing));\nFM_MENU_ATTACH(m, IN(setup));\n', 'names no declared'),
    (A.replace('COMMAND(check)', 'VALUE(check)'), 'check is a command; use COMMAND'),
    ('FM_ACTION(x, .label = "X");\nFM_MENU(m, VALUE(x));\n', 'menu m is never attached'),
    ('FM_ACTION(x, .label = "X");\nFM_MENU(m, VALUE(x));\nFM_MENU_ATTACH(m, IN(nowhere));\n',
     'attached to nothing known: nowhere'),
    ('FM_ACTION(x, .label = "X");\nFM_MENU(m, VALUE(x));\n'
     'FM_MENU_ATTACH(m, REPLACE(setup));\n', 'names a page or menu, not a stock row'),
    ('FM_ACTION(x, .label = "X");\nFM_MENU(m, VALUE(x));\n'
     'FM_MENU_ATTACH(m, REPLACE(nope));\n', 'REPLACE(nope) names no anchor'),
    ('FM_ACTION(x, .label = "X");\nFM_MENU(host, VALUE(x));\nFM_MENU(m, VALUE(x));\n'
     'FM_MENU_ATTACH(host, IN(setup));\nFM_MENU_ATTACH(m, REPLACE(host));\n',
     'REPLACE(host) names a declared node'),
    ('FM_MENU(m, PAGE("M", ROWS(count)));\nFM_MENU_ATTACH(m, IN(setup));\n',
     'ROWS takes a count function, a node function'),
    ('FM_MENU(m, PAGE("M", ROWS(C_count, C_node, C_item, LIMIT(0, 2))));\n'
     'FM_MENU_ATTACH(m, IN(setup));\n', 'LIMIT counts are positive'),
    ('FM_MENU(m, PAGE("M", ROWS(C_count, C_node, C_item, LIMIT(3, 0))));\n'
     'FM_MENU_ATTACH(m, IN(setup));\n', 'LIMIT counts are positive'),
    ('FM_MENU(m, PAGE("M", ROWS(C_count, C_node, C_item, LIMIT(-1, 2))));\n'
     'FM_MENU_ATTACH(m, IN(setup));\n', 'LIMIT takes two to five whole numbers'),
    ('FM_MENU(m, PAGE("M", ROWS(C_count, C_node, C_item, LIMIT(3))));\n'
     'FM_MENU_ATTACH(m, IN(setup));\n', 'LIMIT takes two to five whole numbers'),
    ('FM_MENU(m, PAGE("M", ROWS(C_count, C_node, C_item, LIMIT(3, 2, 1, 1, 1, 1))));\n'
     'FM_MENU_ATTACH(m, IN(setup));\n', 'LIMIT takes two to five whole numbers'),
    ('FM_ACTION(x, .label = "X");\nFM_MENU(m, VALUE(x, LIMIT(3, 2)));\n'
     'FM_MENU_ATTACH(m, IN(setup));\n', 'LIMIT is only given to a ROWS'),
    ('FM_MENU(m, PAGE("M", ROWS(C_count, C_node, C_item, LIMIT(3, 2), LIMIT(4, 2))));\n'
     'FM_MENU_ATTACH(m, IN(setup));\n', 'LIMIT is given more than once'),
    ('FM_MENU(m, PAGE("M", DETAIL_VIEW(Missing)));\nFM_MENU_ATTACH(m, IN(setup));\n',
     'Missing is not a declared view'),
    ('FM_ACTION(x, .label = "X");\nFM_MENU(m, VALUE(x, VALUE(x)));\nFM_MENU_ATTACH(m, IN(setup));\n',
     'a VALUE has no children'),
    ('FM_MENU(m, PAGE("M", GROUP(g), GROUP(g)));\nFM_MENU_ATTACH(m, IN(setup));\n',
     'two children named g'),
    ('FM_MENU(m, PAGE("M", LINK(gone)));\nFM_MENU_ATTACH(m, IN(setup));\n', 'LINK(gone) names no'),
    ('FM_MENU(m, PAGE("M"));\nFM_MENU_ATTACH(m, IN(m));\n', 'cannot be attached inside itself'),
    ('FM_ACTION(x, .label = "X", .count = X_count);\n', 'gives .count and .option together'),
    ('#if 1\n  FM_ACTION(x, .label = "X");\n#endif\n', 'starts its line'),
    ('FM_MENU(m, PAGE("M", LINK(n)));\nFM_MENU(n, LINK(m));\n'
     'FM_MENU_ATTACH(m, IN(setup));\nFM_MENU_ATTACH(n, IN(setup));\n', 'names another link'),
    ('FM_ACTION(x, .label = "X", .run = X_run, FM_CHOICES(x_choices));\n',
     'is a command (.run) and has no options'),
    ('FM_ACTION(x, .label = "X");\nFM_MENU(m, PAGE("M", GROUP(g, "G", TEXT(gText))));\n'
     'FM_MENU_ATTACH(m, IN(setup));\n', 'TEXT is only for a VALUE, COMMAND or PAGE'),
    ('FM_ACTION(x, .label = "X");\nFM_MENU(m, PAGE("M", INFO(i, "I", iText, TEXT(iText))));\n'
     'FM_MENU_ATTACH(m, IN(setup));\n', 'TEXT is only for a VALUE, COMMAND or PAGE'),
    ('FM_ACTION(x, .label = "X");\nFM_MENU(m, VALUE(x, TEXT(xText), TEXT(xText)));\n'
     'FM_MENU_ATTACH(m, IN(setup));\n', 'TEXT is given more than once'),
    ('FM_ACTION(x, .label = "X");\nFM_MENU(m, PAGE("M", VALUE(x, ENTER(mEnter))));\n'
     'FM_MENU_ATTACH(m, IN(setup));\n', 'ENTER is only for a PAGE'),
    ('FM_ACTION(x, .label = "X");\nFM_MENU(m, PAGE("M", GROUP(g, "G", ENTER(gEnter))));\n'
     'FM_MENU_ATTACH(m, IN(setup));\n', 'ENTER is only for a PAGE'),
    ('FM_ACTION(x, .label = "X");\nFM_MENU(m, PAGE("M", INFO(i, "I", iText, LEAVE(mLeave))));\n'
     'FM_MENU_ATTACH(m, IN(setup));\n', 'LEAVE is only for a PAGE'),
    ('FM_MENU(m, PAGE("M", ENTER(mEnter), ENTER(mEnter)));\nFM_MENU_ATTACH(m, IN(setup));\n',
     'ENTER is given more than once'),
    ('FM_ACTION(x, .label = "X");\nFM_MENU(m, PAGE("M", ICON(mIcon), ICON(mIcon)));\n'
     'FM_MENU_ATTACH(m, IN(setup));\n', 'ICON is given more than once'),
    ('FM_MENU(m, PAGE("M", LINK(gone, ICON(mIcon))));\nFM_MENU_ATTACH(m, IN(setup));\n',
     'ICON is not for a LINK'),
    ('FM_MENU(m, PAGE("M", ROWS(mCount, mNode, mItem, ICON(mIcon))));\nFM_MENU_ATTACH(m, IN(setup));\n',
     'ICON is not for a ROWS'),
    ('FM_ACTION(x, .label = "X");\nFM_MENU(m, VALUE(x));\n'
     'FM_MENU_ATTACH(m, IN(setup), ORDER(-1));\n', 'ORDER takes one non-negative integer'),
    ('FM_ACTION(x, .label = "X");\nFM_MENU(m, VALUE(x));\n'
     'FM_MENU_ATTACH(m, IN(setup), ORDER(0x10));\n', 'ORDER takes one non-negative integer'),
    ('FM_ACTION(x, .label = "X");\nFM_MENU(m, VALUE(x));\n'
     'FM_MENU_ATTACH(m, IN(setup), ORDER());\n', 'ORDER takes one non-negative integer'),
    ('FM_ACTION(x, .label = "X");\nFM_MENU(m, VALUE(x));\n'
     'FM_MENU_ATTACH(m, IN(setup), ORDER(1, 2));\n', 'ORDER takes one non-negative integer'),
    ('FM_ACTION(x, .label = "X");\nFM_MENU(m, VALUE(x));\n'
     'FM_MENU_ATTACH(m, IN(setup), ORDER(n));\n', 'ORDER takes one non-negative integer'),
    ('FM_ACTION(x, .label = "X");\nFM_MENU(m, VALUE(x));\n'
     'FM_MENU_ATTACH(m, IN(setup), ORDER(1), ORDER(2));\n', 'ORDER is given more than once'),
    ('FM_ACTION(x, .label = "X");\nFM_MENU(m, VALUE(x));\n'
     'FM_MENU_ATTACH(m, IN(setup), SET_UP_RESET, SET_UP_RESET);\n', 'SET_UP_RESET is given more than once'),
    ('FM_ACTION(x, .label = "X", .read = r, .write = w, .count = c, .option = o,\n'
     '    .option_limit = slots);\n', '.option_limit takes an integer the build can compute'),
    ('FM_ACTION(x, .label = "X", .read = r, .write = w, .count = c, .option = o,\n'
     '    .option_limit = (int)3);\n', '.option_limit takes an integer the build can compute'),
    ('FM_ACTION(x, .label = "X", .read = r, .write = w, .count = c, .option = o,\n'
     '    .option_limit = 2 / 0);\n', '.option_limit divides by zero'),
    ('FM_ACTION(x, .label = "X", .read = r, .write = w, .count = c, .option = o,\n'
     '    .option_names = names);\n', '.option_names without .option_limit'),
    ('static const char *const names[] = {"a", "b"};\n'
     'FM_ACTION(x, .label = "X", .read = r, .write = w, .count = c, .option = o,\n'
     '    .option_limit = 3, .option_names = names);\n', 'gives 2 .option_names'),
    ('FM_ACTION(x, .label = "X", .value = &x, .option_limit = 3, .option_names = names);\n',
     '.option_names without .count and .option'),
    ('FM_ACTION(x, .label = "X", .read = r, .write = w, .count = c, .option = o,\n'
     '    .option_limit = 2, .option_names = missing);\n', 'an array the build cannot read'),
])
def test_the_build_refuses(tmp_path, source, message):
    with pytest.raises(DeclarationError) as error:
        read(tmp_path, a=source, b=B if 'b_row' in source else 'int nothing;\n')
    assert message in str(error.value)
    assert 'a.c:' in str(error.value)


def test_projection_key_header_names_every_record_under_its_guard(tmp_path):
    declarations = read(tmp_path, a='''
FM_ACTION(first, .label = "FIRST", .value = &first);
FM_ACTION(second, .label = "SECOND", .value = &second);
FM_MENU(first_row, VALUE(first));
FM_MENU(second_row, VALUE(second));
FM_MENU_ATTACH(first_row, IN(setup));
FM_MENU_ATTACH(second_row, AFTER(screen_setup));
''')
    keys = fm_declarations.projection_key_header(declarations)
    records = fm_declarations.projection_header(declarations)
    assert '#ifdef FM_PROJECTION_KEY_setup' in keys
    assert '#define FM_PROJECTION_RECORD_KEY_first_row_item FM_PROJECTION_KEY_setup(0)' in keys
    assert '#ifdef FM_PROJECTION_AFTER_screen_setup' in keys
    assert '#define FM_PROJECTION_RECORD_KEY_second_row_item FM_PROJECTION_AFTER_KEY_screen_setup(1)' in keys
    assert 'X70_MENU_ITEM(first_row_item, ' in records
    assert 'X70_MENU_ITEM(second_row_item, ' in records


def test_projection_key_header_numbers_page_children(tmp_path):
    declarations = read(tmp_path, a='''
static const struct FM_ActionChoiceDeclaration levels[] = {{"LOW", 0}, {"HIGH", 1}};
FM_ACTION(level, .label = "LEVEL", .value = &level, FM_CHOICES(levels));
FM_MENU(page, PAGE("PAGE", VALUE(level), GROUP(more, "More", INFO(count, "COUNT", A_countText))));
FM_MENU_ATTACH(page, IN(screen_setup));
''')
    keys = fm_declarations.projection_key_header(declarations)
    assert '#define FM_PROJECTION_RECORD_KEY_page_item FM_PROJECTION_KEY_screen_setup(0)' in keys
    assert '#define FM_PROJECTION_RECORD_KEY_page__level_item 1' in keys
    # A group with a label has a heading row over its rows.
    assert '#define FM_PROJECTION_RECORD_KEY_page__more_item 2' in keys
    assert '#define FM_PROJECTION_RECORD_KEY_page__more__count_item 3' in keys
    records = fm_declarations.projection_header(declarations)
    heading = records[records.index('X70_MENU_ITEM(page__more_item, '):]
    heading = heading[:heading.index('};')]
    # Stock's headings are capitals, whatever case the section title has.
    assert '.label = "MORE"' in heading and '.heading = 1' in heading
    assert '.tree_node = FM_MENU_page__more' in heading


def test_a_group_without_a_label_has_no_heading_row(tmp_path):
    declarations = read(tmp_path, a='''
static const struct FM_ActionChoiceDeclaration levels[] = {{"LOW", 0}, {"HIGH", 1}};
FM_ACTION(level, .label = "LEVEL", .value = &level, FM_CHOICES(levels));
FM_MENU(page, PAGE("PAGE", GROUP(more, VALUE(level))));
FM_MENU_ATTACH(page, IN(screen_setup));
''')
    keys = fm_declarations.projection_key_header(declarations)
    assert '#define FM_PROJECTION_RECORD_KEY_page__more__level_item 1' in keys
    assert 'FM_PROJECTION_RECORD_KEY_page__more_item' not in keys


def test_a_source_may_include_a_header_the_generator_will_write(tmp_path):
    # A declaration generator runs before the build writes the headers it
    # writes, and a source includes fm_menu_declarations.h beside its
    # declarations. The read stands an empty header in for the one not yet
    # written; the ARM compile that follows checks the real header.
    declarations = read(tmp_path, a='''
#include "fm_menu_declarations.h"
FM_ACTION(generated, .label = "GENERATED");
''')
    assert [action.name for action in declarations.actions] == ['generated']


def test_fixed_choice_captions_reach_projected_rows(tmp_path):
    declarations = read(tmp_path, a='''
static const struct FM_ActionChoiceDeclaration levels[] = {{"LOW", 0}, {"HIGH", 1}};
FM_ACTION(level, .label = "LEVEL", .value = &level, FM_CHOICES(levels));
FM_MENU(page, PAGE("PAGE", VALUE(level)));
FM_MENU_ATTACH(page, IN(screen_setup));
''')
    action = next(action for action in declarations.actions if action.name == 'level')
    assert (action.choices, action.captions, action.names) == (2, ('LOW', 'HIGH'), (None, None))
    assert fm_declarations.projection_record_captions(declarations) == {
        'page__level_item': [dict(caption='LOW', name='LOW'),
                             dict(caption='HIGH', name='HIGH')]}
    outputs = dict(fm_declarations.projection_files(declarations))
    assert json.loads(outputs['fm_projection_actions.json']) == {
        'page__level_item': action.number}


def test_a_projected_row_belongs_to_whoever_declared_it(tmp_path):
    """The records are compiled in one library; tools and documents know a
    row by the mod that declared its tree, also inside another mod's page."""
    declarations = read(tmp_path, first='''
static const struct FM_ActionChoiceDeclaration levels[] = {{"LOW", 0}, {"HIGH", 1}};
FM_ACTION(level, .label = "LEVEL", .value = &level, FM_CHOICES(levels));
FM_MENU(page, PAGE("PAGE", VALUE(level)));
FM_MENU_ATTACH(page, IN(screen_setup));
''', second='''
static const struct FM_ActionChoiceDeclaration tones[] = {{"SOFT", 0}, {"HARD", 1}};
FM_ACTION(tone, .label = "TONE", .value = &tone, FM_CHOICES(tones));
FM_MENU(row, VALUE(tone));
FM_MENU_ATTACH(row, IN(page));
''')
    assert fm_declarations.projection_record_owners(declarations) == {
        'page_item': 'first', 'page__level_item': 'first', 'row_item': 'second'}


def test_a_choice_may_give_its_own_name(tmp_path):
    """A choice's name is what saved settings, tools and documents know it
    by; the caption is the name only when the choice gives none."""
    declarations = read(tmp_path, a='''
static const struct FM_ActionChoiceDeclaration ratios[] = {
    {"OFF", 0, 0, "off"},
    {"1.50X", 150, "records at 1.50x", "1.5x"},
    {"2.00X", 200},
};
FM_ACTION(ratio, .label = "RATIO", .value = &ratio, FM_CHOICES(ratios));
FM_MENU(page, PAGE("PAGE", VALUE(ratio)));
FM_MENU_ATTACH(page, IN(screen_setup));
''')
    action = next(action for action in declarations.actions if action.name == 'ratio')
    assert action.names == ('off', '1.5x', None)
    assert fm_declarations.projection_record_captions(declarations) == {
        'page__ratio_item': [dict(caption='OFF', name='off'),
                             dict(caption='1.50X', name='1.5x'),
                             dict(caption='2.00X', name='2.00X')]}


def test_a_computed_action_may_name_its_options(tmp_path):
    declarations = read(tmp_path, a='''
static const char *const slot_names[] = {"none", "c1", "c2"};
FM_ACTION(slots, .label = "RECIPE", .value = &slot, .count = A_count, .option = A_option,
          .option_limit = 3, .option_names = slot_names);
FM_MENU(page, PAGE("PAGE", VALUE(slots)));
FM_MENU_ATTACH(page, IN(screen_setup));
''')
    action = next(action for action in declarations.actions if action.name == 'slots')
    assert (action.option_limit, action.option_names) == (3, ('none', 'c1', 'c2'))
    assert fm_declarations.projection_record_captions(declarations) == {
        'page__slots_item': [dict(name='none'), dict(name='c1'), dict(name='c2')]}


def test_a_computed_action_names_its_options_without_a_table(tmp_path):
    """An option computed while the camera runs may give its own name in
    FM_ActionOption.name, which the record's .choice_name answers; Q then
    needs no fixed .option_names table. The native receiver takes the
    separate Q artwork of every option."""
    declarations = read(tmp_path, a='''
FM_ACTION(ratio, .label = "ASPECT RATIO", .read = R_read, .write = R_write,
          .count = R_count, .option = R_option, .option_limit = 19,
          .assign = FM_ASSIGN_Q | FM_ASSIGN_FN);
FM_MENU(page, PAGE("PAGE", VALUE(ratio)));
FM_MENU_ATTACH(page, IN(screen_setup));
''')
    header = fm_declarations.projection_header(declarations)
    record = header[header.index('X70_MENU_ITEM(page__ratio_item, '):]
    record = record[:record.index('};')]
    assert '.q_assignable' not in record
    assert '.qtile_value' not in record
    assert 'QFN_CHOICES(ratio, FM_ACTION_ratio, 3, 19, 0)' in fm_declarations.action_header(declarations)
    assert '.choice_name = FM_Projection_choiceName,' in record
    assert '.option_names' not in record and 'page__ratio_item_option_names' not in header


def test_the_libraries_it_writes_headers_for_contribute_without_declarations():
    # A diagnosis builds an unavailable mod with its own libraries alone; the menu tree it links still needs its headers.
    assert fm_declarations.contributes('decomp/mods/lib/menu-tree')
    assert fm_declarations.contributes('decomp/mods/lib/menu-tree/exr2')
    assert not fm_declarations.contributes('decomp/mods/lib/libc')


class _PortBody:
    """An SD card body whose mods build from their "xpp" section, as mod_sd_card_a7's bodies do."""

    @staticmethod
    def section(meta):
        return meta.get('xpp') or {}


def _artwork_component(root, name, section):
    directory = root / name
    directory.mkdir()
    (directory / 'mod.json').write_text(json.dumps(dict(name=name, sources=['menu.c'], **section)))
    (directory / 'assets.json').write_text(json.dumps(dict(schema=1, actions={
        'kept.menu.icon': {'stock': '0xff00052c'}, 'x70_only.menu.icon': {'stock': '0xff00052d'}})))
    return name


def test_a_port_keeping_its_bitmaps_keeps_only_the_artwork_of_actions_it_declares(tmp_path, monkeypatch):
    # zone-focus's XPP port keeps its bitmaps but leaves out SET HYPERFOCAL: that artwork is not the body's.
    monkeypatch.setattr(fm_declarations, 'ROOT', tmp_path)
    port = _artwork_component(tmp_path, 'port', dict(xpp=dict(sources=['xpp/menu.c'], bitmap_assets=True)))
    replaced = _artwork_component(tmp_path, 'replaced', dict(xpp=dict(sources=['xpp/menu.c'])))
    shared = _artwork_component(tmp_path, 'shared', {})
    declarations = fm_declarations.Declarations(
        actions=[fm_declarations.Action('kept', False, 'x')], nodes=[], attachments=[], views=[], paths={},
        legacy_enrollments=[], inputs=[], feature_keys={})
    found = fm_declarations.component_action_assets([port, replaced, shared], dict(backend='xp4', name='body'),
                                                    _PortBody(), declarations)
    # The port: its declared action only. A port without its bitmaps: nothing. A shared component: all of it.
    assert [asset['action'] for asset in found] == ['kept', 'kept', 'x70_only']
    assert declarations.inputs == [tmp_path / port / 'assets.json', tmp_path / shared / 'assets.json']
    # An X70 build (no SD card body) reads every component's artwork as before.
    x70 = fm_declarations.component_action_assets([port], dict(backend='arm32', name='x70'), None, declarations)
    assert [asset['action'] for asset in x70] == ['kept', 'x70_only']


def test_firmware_selected_sources_keep_only_the_artwork_of_actions_they_declare(tmp_path, monkeypatch):
    # interval-timer declares EXPOSURE SMOOTHING only in its X-E2S sources.
    monkeypatch.setattr(fm_declarations, 'ROOT', tmp_path)
    split = _artwork_component(tmp_path, 'split', dict(target_sources={'xe2s': ['xe2s.c'], 'x70': ['x70.c']}))
    declarations = fm_declarations.Declarations(
        actions=[fm_declarations.Action('kept', False, 'x')], nodes=[], attachments=[], views=[], paths={},
        legacy_enrollments=[], inputs=[], feature_keys={})
    x70 = fm_declarations.component_action_assets([split], dict(backend='arm32', name='x70'), None, declarations)
    assert [asset['action'] for asset in x70] == ['kept']
    other = fm_declarations.component_action_assets([split], dict(backend='arm32', name='xe2'), None, declarations)
    assert [asset['action'] for asset in other] == ['kept', 'x70_only']
