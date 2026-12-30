"""The X-T3 5.11 stock menu provider inputs (../generate.py).

The generator reads the reviewed target's keyed root list, the UI mode facts
and the tabs the probe captured in the emulator. The image test walks that
keyed list in the registered image, statically, with the target's table
header and row-end key, and checks that each captured stock tab is the table
its key names, row for row. It also reads the image with the provider's rules
(../provider.c): the tables form one tree, every captured row is the sort of
node the probe saw, and every anchor names its own sort of node. It reads
the values' options with the action provider's rules (../actions.c), against
the choices the probe captured, and checks that the function buttons' shared
property belongs to the button rows alone.
"""
import re
import json
from pathlib import Path
import struct
import subprocess
import sys

import pytest

HERE = Path(__file__).resolve().parents[1]
ROOT = HERE.parents[4]

from tools import firmware_registry as registry  # noqa: E402
from tools import stock_facts

FIRMWARE = 'xt3-511'
MAX_ROOTS = 4096
MAX_ROWS = 1024
# Rows a FujiMod build adds to stock pages; the probe ran with FujiMod loaded.
MOD_ROWS = {'DEVTOOLS'}


def load(path):
    return json.loads(Path(path).read_text())


@pytest.fixture(scope='module')
def entry():
    return registry.load(FIRMWARE)


@pytest.fixture(scope='module')
def tree(entry):
    return load(stock_facts.firmware_file(entry, registry.path(entry, 'menu_tree').name))


@pytest.fixture(scope='module')
def menu_layout():
    return load(ROOT / 'decomp/mods/targets' / f'{FIRMWARE}.json')['menu_layout']


@pytest.fixture(scope='module')
def header(tmp_path_factory, entry):
    out = tmp_path_factory.mktemp('stock-menu')
    target = out / 'target.json'
    target.write_text(json.dumps(dict(firmware=FIRMWARE, firmware_sha256=entry['source']['sha256'])))
    subprocess.run([sys.executable, str(HERE / 'generate.py'), '--out', str(out), '--target', str(target),
                    '--inputs', str(out / 'inputs.json')], check=True)
    text = (out / 'fm_stock_menu_facts.h').read_text()
    defines = {}
    for line in text.splitlines():
        if line.startswith('#define '):
            name, _, value = line[len('#define '):].partition(' ')
            defines[name] = value
    return defines, load(out / 'inputs.json'), text


def number(text):
    return int(text.rstrip('u'), 0)


def test_the_header_takes_the_keyed_root_list_and_table_array_from_the_target(header, menu_layout):
    defines, inputs, _ = header
    entry = registry.load(FIRMWARE)
    keys = menu_layout['key_list']
    assert defines['FM_STOCK_MENU_ROOTS_KEYED'] == '1'
    assert number(defines['FM_STOCK_MENU_KEY_LIST']) == int(keys['address'], 0)
    assert number(defines['FM_STOCK_MENU_KEY_STRIDE']) == keys['stride'] == 8
    assert number(defines['FM_STOCK_MENU_TABLE_ARRAY']) == int(menu_layout['table_array'], 0)
    assert set(inputs) == {f'decomp/mods/lib/menu-provider-stock/xp4/bodies/{FIRMWARE}.json',
                           f'decomp/mods/targets/{FIRMWARE}.json',
                           *(str(stock_facts.firmware_file(entry, name).relative_to(ROOT))
                             for name in ('facts.json', 'menu-tree.generated.json'))}


def test_the_header_takes_the_ui_mode_from_the_facts(header, entry):
    defines, _, _ = header
    facts = load(stock_facts.firmware_file(entry, 'facts.json'))['facts']
    assert number(defines['FM_STOCK_MENU_MODE_ADDRESS']) == facts['ui_mode']['value']
    for name, value in facts['ui_modes']['value'].items():
        assert number(defines[f'FM_STOCK_MENU_MODE_{name.upper()}']) == value


def test_the_tab_roots_are_the_captured_tabs_in_menu_order(header, tree):
    defines, _, _ = header
    captured = []
    for tab in tree['tabs']:
        if tab['tab_key'] not in captured:
            captured.append(tab['tab_key'])
    keys = [number(k) for k in defines['FM_STOCK_MENU_TAB_KEYS'].strip('{} ').split(', ')]
    assert keys == captured and number(defines['FM_STOCK_MENU_TAB_COUNT']) == len(captured)
    titles = {tab['tab']: tab['tab_key'] for tab in tree['tabs']}
    assert number(defines['FM_STOCK_MENU_PLAYBACK_ROOT']) == titles['PLAYBACK']
    assert number(defines['FM_STOCK_MENU_SETUP_ROOT']) == titles['SET UP']
    assert number(defines['FM_STOCK_MENU_SHOOTING_ROOT']) == titles['SHOOTING']


# The grouped SHOOTING MENU's sections: title, captured tab, captured row labels listed first, and
# whether the section then takes the rest of its tab.
SECTIONS = [
    ('IMAGE QUALITY', 'I.Q.', ['IMAGE SIZE', 'IMAGE QUALITY', 'RAW RECORDING', 'COLOR SPACE', 'LONG EXPOSURE NR',
                               'LENS MODULATION OPTIMIZER', 'PIXEL MAPPING'], False),
    ('IMAGE PROCESSING', 'I.Q.', ['FILM SIMULATION', 'B & W ADJ. (Warm/Cool)', 'GRAIN EFFECT',
                                  'COLOR CHROME EFFECT', 'WHITE BALANCE', 'DYNAMIC RANGE', 'D RANGE PRIORITY',
                                  'HIGHLIGHT TONE', 'SHADOW TONE', 'COLOR', 'SHARPNESS', 'NOISE REDUCTION',
                                  'SELECT CUSTOM SETTING', 'EDIT/SAVE CUSTOM SETTING'], True),
    ('AF/MF SETTING', 'AF/MF', [], True),
    ('SHOOTING SETTING', 'SHOOTING', [], True),
    ('FLASH SETTING', 'FLASH', [], True),
    ('MOVIE SETTING', 'MOVIE', [], True),
]


def test_the_sections_group_the_rec_tabs_rows_by_their_captured_labels(header, tree):
    defines, _, text = header
    end = number(defines['FM_STOCK_MENU_SECTION_END'])
    found = re.findall(r'\{"([^"]+)", (0x[0-9a-f]+)u, ([01]), \{([^}]*)\}\}',
                       text.partition('#define FM_STOCK_MENU_SECTIONS')[2])
    assert number(defines['FM_STOCK_MENU_SECTION_COUNT']) == len(found) == len(SECTIONS)
    titles = {tab['tab_key']: tab['tab'] for tab in tree['tabs']}
    labels = {(node['tab'], node['row_key']): node['label'] for node in tree['nodes'] if node['depth'] == 0}
    longest = 0
    for (title, tab, remaining, keys), (want_title, want_tab, want_labels, want_remaining) in zip(found, SECTIONS):
        keys = [k.strip() for k in keys.split(',')]
        assert keys[-1] == 'FM_STOCK_MENU_SECTION_END' and end == 0xffff
        keys = [int(k, 0) for k in keys[:-1]]
        longest = max(longest, len(keys) + 1)
        assert (title, titles[int(tab, 0)], bool(int(remaining))) == (want_title, want_tab, want_remaining)
        assert [labels[(want_tab, key)] for key in keys] == want_labels
    assert number(defines['FM_STOCK_MENU_SECTION_KEYS']) == longest
    # Every REC tab but SET UP and MY MENU is grouped; every row of a tab is listed once.
    grouped = {tab for _, tab, _, _ in SECTIONS}
    assert grouped == {'I.Q.', 'AF/MF', 'SHOOTING', 'FLASH', 'MOVIE'}
    for tab in grouped:
        named = [label for _, at, rows, _ in SECTIONS if at == tab for label in rows]
        assert len(named) == len(set(named)) and [rest for _, at, _, rest in SECTIONS if at == tab].count(True) == 1


class Image:
    def __init__(self, entry):
        self.regions = registry.mapped_regions(entry)

    def read(self, address, size):
        for base, data in self.regions:
            if base <= address and address + size <= base + len(data):
                return data[address - base:address - base + size]
        raise KeyError(f'{address:#x} is not mapped')

    def word(self, address):
        return struct.unpack('<I', self.read(address, 4))[0]

    def half(self, address):
        return struct.unpack('<H', self.read(address, 2))[0]


@pytest.fixture(scope='module')
def image(entry):
    # The unpack request removes a registered source that still holds its LFS pointer
    # before it materializes it (tools/checked_inputs.py), so skip before asking for it.
    from tools.workspace import lfs
    source = registry.relative_registry_path(entry['source']['path'])
    if not source.is_file() or lfs.pointer(source) is not None:
        pytest.skip(f"needs the {FIRMWARE} update file; {entry['source']['path']} is an LFS pointer "
                    "or missing (materialize it with a scoped git lfs checkout)")
    try:
        return Image(entry)
    except Exception as error:  # noqa: BLE001 - the unpack graph raises its own registry and build errors
        pytest.skip(f'needs the mapped {FIRMWARE} image: {type(error).__name__}: {error}')


@pytest.fixture(scope='module')
def roots(image, menu_layout):
    keys = menu_layout['key_list']
    base, stride = int(keys['address'], 0), keys['stride']
    found = {}
    for index in range(MAX_ROOTS + 1):
        assert index < MAX_ROOTS, 'keyed root list lacks a zero-table terminator'
        table = image.word(base + index * stride + 4)
        if not table:
            break
        key = image.half(base + index * stride)
        assert key not in found, f'keyed root list repeats key {key:#x}'
        found[key] = table
    return found


def rows(image, menu_layout, table):
    fields = {f['name']: f['offset'] for f in menu_layout['table_header']['fields']}
    end = int(menu_layout['row_end'], 0)
    start = image.word(table + fields['rows'])
    keys = []
    for row in range(MAX_ROWS + 1):
        assert row < MAX_ROWS, f'table {table:#x} rows lack the end key'
        key = image.word(start + 8 * row)
        if key == end:
            return keys
        keys.append(key)


def test_every_keyed_root_names_a_table_holding_its_key(image, menu_layout, roots):
    """Each keyed table repeats its key as its u16 index, and its id selects it in table_array."""
    fields = {f['name']: f['offset'] for f in menu_layout['table_header']['fields']}
    array = int(menu_layout['table_array'], 0)
    assert len(roots) > 200
    for key, table in roots.items():
        assert image.half(table + fields['index']) == key
        assert image.word(array + 4 * image.word(table + fields['id'])) == table


def test_each_captured_stock_tab_is_its_keyed_table_row_for_row(image, menu_layout, roots, tree):
    checked = set()
    for tab in tree['tabs']:
        key = tab['tab_key']
        if key in checked:
            continue
        checked.add(key)
        assert key in roots, f"captured tab {tab['tab']} {key:#x} is not a keyed root"
        captured = [n['row_key'] for n in tree['nodes']
                    if n['tab_key'] == key and n['depth'] == 0 and n.get('label') not in MOD_ROWS]
        assert rows(image, menu_layout, roots[key]) == captured, tab['tab']
    assert len(checked) == 8


# The firmware's own name of each captured tab's table. Its place among the packed
# UI_MENU_TBLID_ names is the table's id (as lib/menu/xpp-layout reads it).
TAB_TABLES = {'I.Q.': 'UIMENUCOM_RECMENU_IMAGE_TBL', 'AF/MF': 'UIMENUCOM_RECMENU_FOCUS_TBL',
              'SHOOTING': 'UIMENUCOM_RECMENU_REC_TBL', 'FLASH': 'UIMENUCOM_RECMENU_FLASH_TBL',
              'MOVIE': 'UIMENUCOM_RECMENU_MOVIE_TBL', 'SET UP': 'UIMENUCOM_SETUP_TBL',
              'MY MENU': 'UIMENUCOM_RECMENU_MYMENU_TBL', 'PLAYBACK': 'UIMENUCOM_PLAYMENU_TBL'}
NAME_PREFIX = b'UI_MENU_TBLID_'


def name_ordinal(image, name):
    """The place of UI_MENU_TBLID_<name> among the packed table names before it."""
    needle = b'\0' + NAME_PREFIX + name.encode() + b'\0'
    found = [(data, data.find(needle)) for _, data in image.regions if needle in data]
    assert len(found) == 1, f'no single {NAME_PREFIX.decode()}{name} string'
    data, at = found[0]
    at += 1
    ordinal = 0
    while True:
        end = at
        while data[end - 1:end] == b'\0':
            end -= 1
        begin = data.rfind(b'\0', 0, end) + 1
        if data[begin:begin + len(NAME_PREFIX)] != NAME_PREFIX or begin >= at:
            return ordinal
        ordinal, at = ordinal + 1, begin


def test_each_captured_tab_title_names_the_firmware_table_of_its_key(header, image, menu_layout, roots, tree):
    """The roles come from captured titles; the firmware names the same tables."""
    defines, _, _ = header
    fields = {f['name']: f['offset'] for f in menu_layout['table_header']['fields']}
    titles = {tab['tab']: tab['tab_key'] for tab in tree['tabs']}
    assert set(titles) == set(TAB_TABLES)
    for title, name in TAB_TABLES.items():
        assert image.word(roots[titles[title]] + fields['id']) == name_ordinal(image, name), title
    for role, title in (('PLAYBACK', 'PLAYBACK'), ('SETUP', 'SET UP'), ('SHOOTING', 'SHOOTING')):
        assert number(defines[f'FM_STOCK_MENU_{role}_ROOT']) == titles[title]


# What each anchor the header maps names, by captured labels: a tab, or the
# tab and rows that lead to the node.
PAGE_ANCHORS = {'shooting': 'SHOOTING', 'setup': 'SET UP', 'playback': 'PLAYBACK', 'af_mf': 'AF/MF',
                'movie': 'MOVIE', 'screen_setup': 'SET UP/SCREEN SET-UP', 'save_data': 'SET UP/SAVE DATA SET-UP',
                'power_management': 'SET UP/POWER MANAGEMENT', 'button_dial': 'SET UP/BUTTON/DIAL SETTING',
                'edit_custom_setting': 'I.Q./EDIT/SAVE CUSTOM SETTING', 'my_menu': 'MY MENU',
                'movie_mode': 'MOVIE/MOVIE MODE'}
ROW_ANCHORS = {'shooting_film_simulation': 'I.Q./FILM SIMULATION', 'highlight_tone': 'I.Q./HIGHLIGHT TONE',
               'shadow_tone': 'I.Q./SHADOW TONE', 'noise_reduction': 'I.Q./NOISE REDUCTION',
               'dynamic_range': 'I.Q./DYNAMIC RANGE', 'image_size': 'I.Q./IMAGE SIZE',
               'image_quality': 'I.Q./IMAGE QUALITY', 'long_exposure_nr': 'I.Q./LONG EXPOSURE NR',
               'white_balance': 'I.Q./WHITE BALANCE', 'color': 'I.Q./COLOR', 'sharpness': 'I.Q./SHARPNESS',
               'interlock_spot_ae_focus_area': 'AF/MF/INTERLOCK SPOT AE & FOCUS AREA',
               'touch_screen_mode': 'AF/MF/TOUCH SCREEN MODE', 'self_timer': 'SHOOTING/SELF-TIMER',
               'shutter_type': 'SHOOTING/SHUTTER TYPE',
               'ae_af_lock_mode': 'SET UP/BUTTON/DIAL SETTING/AE/AF-LOCK MODE'}
NO_KEY = 0xffffffff


@pytest.fixture(scope='module')
def anchors(header):
    """{macro: {anchor: [tab key, row keys...]}} from the header's anchor lists."""
    text = header[2]
    found = {}
    for macro in ('FM_STOCK_MENU_PAGE_ANCHORS', 'FM_STOCK_MENU_ROW_ANCHORS'):
        body = re.search(rf'#define {macro}\(X\)((?:.*\\\n)*.*)', text).group(1)
        found[macro] = {name.removeprefix('FM_STOCK_MENU_PLACE_').lower(): [k for k in (number(a), number(b), number(c)) if k != NO_KEY]
                        for name, a, b, c in re.findall(r'X\((\w+), (\w+), (\w+), (\w+)\)',
                                                        body.replace('FM_STOCK_MENU_NO_KEY', hex(NO_KEY)))}
    return found['FM_STOCK_MENU_PAGE_ANCHORS'], found['FM_STOCK_MENU_ROW_ANCHORS']


def captured_labels(tree, keys):
    """The captured tab title and row labels the keys lead to."""
    tab = next(t['tab'] for t in tree['tabs'] if t['tab_key'] == keys[0])
    labels = [tab]
    for depth in range(1, len(keys)):
        found = [n for n in tree['nodes'] if n['tab_key'] == keys[0] and n['depth'] == depth - 1
                 and n['path_labels'][:-1] == labels[1:] and n['row_key'] == keys[depth]]
        assert len(found) == 1, (keys, depth)
        labels.append(found[0]['label'])
    return '/'.join(labels)


def test_each_anchor_is_the_captured_node_of_its_labels(anchors, tree):
    pages, rows_ = anchors
    shared = {name.lower() for name in re.findall(
        r'^\s*FM_STOCK_MENU_PLACE_([A-Z][A-Z0-9_]*)\s*,',
        (ROOT / 'decomp/mods/lib/stock-menu/include/fm_stock_menu.h').read_text(), re.M)} - {'none', 'count'}
    assert {name: captured_labels(tree, keys) for name, keys in pages.items()} == PAGE_ANCHORS
    assert {name: captured_labels(tree, keys) for name, keys in rows_.items()} == ROW_ANCHORS
    assert set(pages) | set(rows_) <= shared - {'count'} and not set(pages) & set(rows_)


class Rules:
    """provider.c's reading of stock's tables, over the mapped image."""
    PAGE_PICKER_PROPERTY = 0x38e
    NEST_LIMIT = 8

    def __init__(self, image, menu_layout, roots):
        self.image, self.roots = image, roots
        self.fields = {f['name']: f['offset'] for f in menu_layout['table_header']['fields']}
        self.end, self.array = int(menu_layout['row_end'], 0), int(menu_layout['table_array'], 0)
        self.tabs = {self.table_at(self.field(roots[key], 'parent')) for key in (0x49, 0x50)}

    def field(self, table, name):
        at = table + self.fields[name]
        return {'kind': lambda: self.image.read(at, 1)[0], 'property': lambda: self.image.half(at)}.get(
            name, lambda: self.image.word(at))()

    def table_at(self, address):
        if not address:
            return None
        try:
            table_id = self.field(address, 'id')
            if table_id < 0xfff and self.image.word(self.array + 4 * table_id) == address and \
                    self.field(address, 'rows'):
                return address
        except KeyError:
            pass
        return None

    def rows(self, table):
        start = self.field(table, 'rows')
        found = []
        for row in range(MAX_ROWS):
            key = self.image.word(start + 8 * row)
            if key == self.end:
                return found
            found.append((key, self.image.word(start + 8 * row + 4)))
        return []

    def holds_settings(self, table, depth=0):
        if self.field(table, 'property') == self.PAGE_PICKER_PROPERTY:
            return False
        page = self.field(table, 'kind') in (4, 6)
        return any((child := self.table_at(address)) and
                   (page or (depth < self.NEST_LIMIT and self.holds_settings(child, depth + 1)))
                   for _, address in self.rows(table))

    def row_page(self, table, raw):
        child = self.table_at(self.rows(table)[raw][1])
        if child and (self.table_at(self.field(child, 'parent')) in self.tabs or self.holds_settings(child)):
            return child
        return None

    def sort(self, table, raw):
        if self.row_page(table, raw):
            return 'PAGE'
        return 'VALUE' if self.table_at(self.rows(table)[raw][1]) else 'COMMAND'

    def owns(self, table, raw, page):
        rows_ = self.rows(table)
        return self.table_at(self.field(page, 'parent')) == table and \
            all(rows_[earlier][1] != rows_[raw][1] for earlier in range(raw))

    def word(self, table, raw, at):
        resources = self.field(table, 'resources')
        return self.image.word(resources + 0x30 * raw + 4 * at) if resources else 0

    def shown(self, table, raw):
        return any(self.word(table, raw, at) for at in (2, 3, 4))

    def options(self, setting):
        """The stock keys of a value's options as actions.c lists them, or None: no action."""
        property_ = self.field(setting, 'property')
        if not property_ or property_ == 9:
            return None
        keys = []
        for raw, (key, child) in enumerate(self.rows(setting)):
            group = None
            if property_ != self.PAGE_PICKER_PROPERTY and not self.word(setting, raw, 2):
                group = self.table_at(child)
            for table, at, option in ([(group, inner, k) for inner, (k, _) in enumerate(self.rows(group))]
                                      if group else [(setting, raw, key)]):
                if not self.shown(table, at):
                    return None
                keys.append(option)
        return keys or None

    def follow(self, keys):
        """The table and row the keys lead to (row None for a tab)."""
        table, raw = self.roots[keys[0]], None
        for key in keys[1:]:
            if raw is not None:
                table = self.row_page(table, raw)
                assert table, keys
            found = [at for at, (row_key, _) in enumerate(self.rows(table)) if row_key == key]
            assert len(found) == 1, keys
            raw = found[0]
        return table, raw


@pytest.fixture(scope='module')
def rules(image, menu_layout, roots):
    return Rules(image, menu_layout, roots)


def test_the_provider_reads_the_image_as_one_tree(rules):
    """Every page sits at one row of the table it names, and every link leads to such a page."""
    walked, links, pending = set(), set(), list(rules.tabs)
    while pending:
        table = pending.pop()
        assert table not in walked, f'{table:#x} is listed twice'
        walked.add(table)
        for raw in range(len(rules.rows(table))):
            page = rules.row_page(table, raw)
            if page and rules.owns(table, raw, page):
                pending.append(page)
            elif page:
                links.add(page)
    assert links <= walked and len(walked) > 70


# Captured rows the probe opens differently from the provider: a screen stock
# draws itself (kind 7, rows without captions), which the probe walks as a page.
PROBE_PAGES_STOCK_DRAWS = {'FLASH/FLASH FUNCTION SETTING'}
PROBE_SORTS = {'page': 'PAGE', 'field-group': 'PAGE', 'editor': 'PAGE', 'picker': 'VALUE', 'toggle': 'VALUE',
               'text-entry': 'VALUE', 'page-picker': 'VALUE', 'action': 'COMMAND', 'leaf-action': 'COMMAND',
               'property-only': 'COMMAND'}


def test_each_captured_row_is_the_sort_of_node_the_probe_saw(rules, tree):
    seen = {}
    for node in tree['nodes']:
        if node.get('label') in MOD_ROWS or (node['path_labels'] and node['path_labels'][0] in MOD_ROWS):
            continue
        table = rules.roots[node['tab_key']]
        for raw in node['path'][:-1]:
            table = rules.table_at(rules.rows(table)[raw][1])
        raw = node['path'][-1]
        assert rules.rows(table)[raw][0] == node['row_key'], node['id']
        where = '/'.join([node['tab']] + [str(label) for label in node['path_labels']])
        sort = rules.sort(table, raw)
        seen[where] = sort
        if where not in PROBE_PAGES_STOCK_DRAWS:
            assert sort == PROBE_SORTS[node['ok_action']], where
    assert all(seen[where] == 'VALUE' for where in PROBE_PAGES_STOCK_DRAWS) and len(seen) > 600


def test_each_anchor_names_its_sort_of_node_in_the_image(anchors, rules):
    pages, rows_ = anchors
    for name, keys in pages.items():
        table, raw = rules.follow(keys)
        assert raw is None or rules.sort(table, raw) == 'PAGE', name
    for name, keys in rows_.items():
        table, raw = rules.follow(keys)
        assert raw is not None and rules.sort(table, raw) == 'VALUE', name


# Captured choices the probe unfolds otherwise than the action provider: a list
# of Q menu slots that each open the same item table, and a row whose options
# carry captions and also open tables of their own.
PROBE_UNFOLDS = {'SET UP/BUTTON/DIAL SETTING/EDIT/SAVE QUICK MENU',
                 'SET UP/BUTTON/DIAL SETTING/FUNCTION (Fn) SETTING/Bluetooth'}
# Lists FujiMod extends at run time (its own functions follow stock's).
FUJIMOD_EXTENDS = 'SET UP/BUTTON/DIAL SETTING/FUNCTION (Fn) SETTING/'


def test_each_captured_value_lists_the_captured_choices(rules, tree):
    counts = {'listed': 0, 'extended': 0, 'stock draws': 0}
    for node in tree['nodes']:
        if node.get('choices') is None or node.get('label') in MOD_ROWS or \
                (node['path_labels'] and node['path_labels'][0] in MOD_ROWS):
            continue
        table = rules.roots[node['tab_key']]
        for raw in node['path'][:-1]:
            table = rules.table_at(rules.rows(table)[raw][1])
        raw = node['path'][-1]
        if rules.sort(table, raw) != 'VALUE':
            continue
        where = '/'.join([node['tab']] + [str(label) for label in node['path_labels']])
        if where in PROBE_UNFOLDS:
            continue
        options = rules.options(rules.table_at(rules.rows(table)[raw][1]))
        captured = [choice['key'] for choice in node['choices']]
        if options is None:
            # Stock draws the list itself: the probe found no caption either.
            assert any(choice['label'] is None for choice in node['choices']), where
            counts['stock draws'] += 1
        elif where.startswith(FUJIMOD_EXTENDS):
            assert captured[:len(options)] == options and len(captured) > len(options), where
            counts['extended'] += 1
        else:
            assert options == captured, where
            counts['listed'] += 1
    assert counts['listed'] > 300 and counts['extended'] and counts['stock draws']


# The function buttons' shared property (targets/xt3-511.json, menu_function_button):
# stock's getter and applier pick the button from the open row's key, L1 key 2 to R4 key 9.
BUTTON_PROPERTY = 0x25a


def test_the_function_buttons_share_one_property_keyed_by_their_rows(rules):
    """actions.c opens a row in menu_function_button by its key: the values of that property are the eight
    button rows of one table, keys 2 to 9."""
    walked, pending, buttons = set(), list(rules.tabs), {}
    while pending:
        table = pending.pop()
        if table in walked:
            continue
        walked.add(table)
        for raw, (key, child) in enumerate(rules.rows(table)):
            page = rules.row_page(table, raw)
            if page:
                pending.append(page)
            elif (setting := rules.table_at(child)) and rules.field(setting, 'property') == BUTTON_PROPERTY:
                buttons.setdefault(table, []).append(key)
    assert len(buttons) == 1, buttons
    assert list(buttons.values()) == [list(range(2, 10))], buttons


def captured_setting(rules, node):
    """The table and row of a captured node, and the option table the row opens."""
    table = rules.roots[node['tab_key']]
    for raw in node['path'][:-1]:
        table = rules.table_at(rules.rows(table)[raw][1])
    raw = node['path'][-1]
    return table, raw, rules.table_at(rules.rows(table)[raw][1])


def test_the_toggles_are_the_captured_on_off_values(header, rules, tree):
    """actions.c reads a value as a toggle when its option table's property is listed and it has two
    options: every value the probe captured as ON/OFF, and no other value."""
    defines, _, _ = header
    listed = [number(k) for k in defines['FM_STOCK_MENU_TOGGLE_PROPERTIES'].strip('{} ').split(', ')]
    toggles = [node for node in tree['nodes'] if node['ok_action'] == 'toggle']
    assert listed == sorted({node['property'] for node in toggles}) and len(toggles) > 50
    for node in toggles:
        table, raw, setting = captured_setting(rules, node)
        assert rules.sort(table, raw) == 'VALUE', node['id']
        assert rules.options(setting) == [choice['key'] for choice in node['choices']], node['id']
        assert len(node['choices']) == 2 and {c['label'] for c in node['choices']} == {'ON', 'OFF'}, node['id']


def test_iso_auto_setting_options_each_open_its_settings_page(rules, tree):
    """actions.c names the page an option row opens: ISO AUTO SETTING's AUTO1 to AUTO3 open the page of
    the setting stock edits, which the probe walked below each of them."""
    node = next(node for node in tree['nodes'] if node['ok_action'] == 'page-picker')
    table, raw, setting = captured_setting(rules, node)
    pages = {rules.row_page(setting, at) for at in range(len(rules.rows(setting)))}
    assert len(pages) == 1 and None not in pages
    page = pages.pop()
    walked = [n for n in tree['nodes'] if n['tab_key'] == node['tab_key'] and n['path'][:-2] == node['path']
              and len(n['path']) == len(node['path']) + 2]
    assert walked and {n['path'][-2] for n in walked} == set(range(len(rules.rows(setting))))
    assert [k for k, _ in rules.rows(page)] == [n['row_key'] for n in walked if n['path'][-2] == 0]


def test_edit_save_quick_menu_is_the_q_slots_property(rules, tree):
    """actions.c gives the Q slots' property (0x240) no action: its 16 slot rows all open one function
    table (property 0x241), while stock keeps slot n's function in property 0x241 + n."""
    node = next(node for node in tree['nodes'] if node['label'] == 'EDIT/SAVE QUICK MENU')
    table, raw, setting = captured_setting(rules, node)
    assert rules.sort(table, raw) == 'VALUE' and rules.field(setting, 'property') == 0x240
    slots = rules.rows(setting)
    assert len(slots) == 16
    assert {rules.field(rules.table_at(child), 'property') for _, child in slots} == {0x241}


NUMBER = re.compile(r'^\s*[+-]?\d+(\.\d+)?$')


def test_each_captured_scale_is_listed_from_its_highest_step(tree):
    """actions.c lists a value whose options are all numbers as a range from its lowest step; stock
    lists every captured scale from its highest step down, the order the range reverses. A value that
    lists its numbers twice has two axes in groups (EVF and LCD COLOR ADJUSTMENT), which is no range."""
    scales = {}
    for node in tree['nodes']:
        labels = [choice.get('label') or '' for choice in node.get('choices') or ()]
        if len(labels) < 3 or not all(NUMBER.match(label) for label in labels) or len(set(labels)) < len(labels):
            continue
        numbers = [float(label) for label in labels]
        scales['/'.join([node['tab']] + [str(label) for label in node['path_labels']])] = numbers
        assert numbers == sorted(numbers, reverse=True) and len(set(numbers)) == len(numbers), (node['id'], labels)
    assert {'I.Q./SHARPNESS', 'SET UP/SCREEN SET-UP/LCD BRIGHTNESS', 'MOVIE/ZEBRA LEVEL'} <= set(scales), sorted(scales)
