"""Static generator and firmware-image verification for lib/stock-menu/xp4.

Exercises generate.py on both xt4-212 and xt3-511, checks strict refusal on
missing/invalid/non-XP4 inputs (exit 78, no cross-body fallback), walks the
registered firmware images (FWUP0024.DAT, FWUP0019.DAT) to verify tabs,
captured nodes and emitted FM_STOCK_MENU_XP4_PLACES entries, and guards that
the hand-authored XP4 implementation holds no raw FUN_/DAT_ symbols.
"""
from hashlib import sha256
import json
from pathlib import Path
import re
import runpy
import struct
import subprocess
import sys

import pytest

HERE = Path(__file__).resolve().parents[1]
ROOT = HERE.parents[4]
GENERATOR = HERE / 'generate.py'

from tools import firmware_registry as registry  # noqa: E402
from tools import stock_facts  # noqa: E402
from tools.bringup.locators.firmware_image import FirmwareImage  # noqa: E402

MOD_ROWS = {'DEVTOOLS', 'FUJIMOD SET-UP'}
MOD_ROW_KEY = 0x7f10  # lib/menu/xpp assigns injected mod row keys from here upward
EXPECTED_PAGE_KINDS = {
    'xt4-212': 0x88,
    'xt3-511': 0x50,
}
EXPECTED_STOCK_ONLY_PROPERTIES = {
    'xt4-212': [0x102, 0x135, 0x3d2, 0x561],
    'xt3-511': [0x57, 0x87, 0x4df, 0x4e0, 0x405],
}
EXPECTED_ROW_CHOICE_PROPERTIES = {
    'xt4-212': {0xf4, 0x111, 0x35a, 0x35b, 0x3d2, 0x3d3, 0x3f2, 0x3f3, 0x535, 0x536, 0x561},
    'xt3-511': {0x4a, 0x62, 0x2bc, 0x2bd, 0x3d7, 0x3d8, 0x405, 0x4df, 0x4e0},
}
EXPECTED_ROW_CHOICE_TABLE_COUNT = {
    'xt4-212': 12,
    'xt3-511': 9,
}
EXPECTED_SEPARATE_MOVIE = {
    'xt4-212': True,
    'xt3-511': False,
}
STOCK_ONLY_BLOCK_RE = re.compile(
    r'#define\s+FM_STOCK_MENU_XP4_STOCK_ONLY_PROPERTIES\(X\)\s*\\\n((?:[ \t]*X\([^)]+\)(?:[ \t]*\\)?\n?)+)'
)
STOCK_ONLY_ENTRY_RE = re.compile(r'X\((0x[0-9a-fA-F]+|\d+)u\)')
PLACE_RE = re.compile(
    r'X\((FM_STOCK_MENU_PLACE_[A-Z0-9_]+),\s*(0x[0-9a-fA-F]+)u,\s*(\d+)u,\s*'
    r'(0x[0-9a-fA-F]+|FM_STOCK_MENU_XP4_NO_KEY)u?,\s*'
    r'(0x[0-9a-fA-F]+|FM_STOCK_MENU_XP4_NO_KEY)u?,\s*'
    r'(0x[0-9a-fA-F]+|FM_STOCK_MENU_XP4_NO_KEY)u?\)'
)


def _run_generator(out_dir, target_path, inputs_path):
    return subprocess.run(
        [sys.executable, str(GENERATOR), '--out', str(out_dir),
         '--target', str(target_path), '--inputs', str(inputs_path)],
        cwd=ROOT,
        text=True,
        capture_output=True,
    )


def _read_header(header_text):
    defines = {}
    for name, value in re.findall(r'^#define\s+(FM_STOCK_MENU_XP4_[A-Z0-9_]+)\s+(0x[0-9a-fA-F]+|\d+)u$',
                                      header_text, re.M):
        defines[name] = int(value, 0)
    places = []
    for place, tab_key, depth, k0, k1, k2 in PLACE_RE.findall(header_text):
        raw_keys = [k0, k1, k2][:int(depth)]
        keys = [int(k, 0) for k in raw_keys]
        places.append((place, int(tab_key, 0), int(depth), keys))
    stock_only_match = STOCK_ONLY_BLOCK_RE.search(header_text)
    stock_only_props = (
        [int(value, 0) for value in STOCK_ONLY_ENTRY_RE.findall(stock_only_match.group(1))]
        if stock_only_match else []
    )
    return defines, places, stock_only_props


class _ImageTables:
    def __init__(self, firmware_id):
        self.entry = registry.load(firmware_id)
        self.target = json.loads((ROOT / 'decomp/mods/targets' / f'{firmware_id}.json').read_text())
        self.tree = json.loads(stock_facts.firmware_file(self.entry, registry.path(self.entry, 'menu_tree').name).read_text())
        self.layout = self.target['menu_layout']
        self.row_end = int(self.layout['row_end'], 0)
        self.table_array = int(self.layout['table_array'], 0)
        self.key_list = int(self.layout['key_list']['address'], 0)
        self.stride = self.layout['key_list']['stride']
        self.image = FirmwareImage(firmware_id)
        self.roots = self._walk_key_list()

    def _walk_key_list(self):
        roots = {}
        for i in range(4096):
            key, addr = struct.unpack('<H2xI', self.image.read(self.key_list + i * self.stride, 8))
            if addr == 0:
                return roots
            roots[key] = addr
        raise AssertionError('key_list did not terminate within 4096 entries')

    def header(self, addr):
        idx, kind, flags, prop, _res, rpp, _zero, parent, rows_p, res_p, tid = struct.unpack(
            '<HBBHHIIIIII', self.image.read(addr, 0x20)
        )
        return dict(addr=addr, index=idx, kind=kind, flags=flags, property=prop,
                    rows_per_page=rpp, parent=parent, rows=rows_p, resources=res_p, id=tid)

    def rows(self, addr):
        hdr = self.header(addr)
        if not hdr['rows']:
            return hdr, []
        out = []
        for i in range(1024):
            key, child = struct.unpack('<II', self.image.read(hdr['rows'] + i * 8, 8))
            if key == self.row_end:
                return hdr, out
            out.append((key, child))
        raise AssertionError(f'table {addr:#x} did not terminate within 1024 rows')

    def records(self, addr, count):
        hdr = self.header(addr)
        if not hdr['resources'] or count <= 0:
            return []
        return [
            struct.unpack('<12I', self.image.read(hdr['resources'] + i * 0x30, 0x30))
            for i in range(count)
        ]

    def array_entry(self, tid):
        return struct.unpack('<I', self.image.read(self.table_array + tid * 4, 4))[0]


@pytest.mark.parametrize('firmware_id', ('xt4-212', 'xt3-511'))
def test_generate_and_receipt(tmp_path, firmware_id):
    out_dir = tmp_path / firmware_id
    inputs_path = tmp_path / f'{firmware_id}.inputs.json'
    target_path = ROOT / 'decomp/mods/targets' / f'{firmware_id}.json'
    result = _run_generator(out_dir, target_path, inputs_path)
    assert result.returncode == 0, result.stderr

    header_path = out_dir / 'fm_stock_menu_xp4_facts.h'
    assert header_path.is_file()
    defines, places, stock_only_props = _read_header(header_path.read_text())

    for required in (
        'FM_STOCK_MENU_XP4_ROW_END',
        'FM_STOCK_MENU_XP4_KEY_LIST',
        'FM_STOCK_MENU_XP4_TABLE_ARRAY',
        'FM_STOCK_MENU_XP4_MODE_ADDRESS',
        'FM_STOCK_MENU_XP4_MODE_REC',
        'FM_STOCK_MENU_XP4_MODE_PLAY',
        'FM_STOCK_MENU_XP4_MODE_SETUP_REC',
        'FM_STOCK_MENU_XP4_MODE_SETUP_PLAY',
        'FM_STOCK_MENU_XP4_REC_TAB_KEY',
        'FM_STOCK_MENU_XP4_SETUP_TAB_KEY',
        'FM_STOCK_MENU_XP4_PLAYBACK_TAB_KEY',
        'FM_STOCK_MENU_XP4_MOVIE_TAB_KEY',
        'FM_STOCK_MENU_XP4_PAGE_KINDS',
    ):
        assert required in defines, f'{firmware_id}: missing {required}'
    assert defines['FM_STOCK_MENU_XP4_PAGE_KINDS'] == EXPECTED_PAGE_KINDS[firmware_id]
    assert stock_only_props == EXPECTED_STOCK_ONLY_PROPERTIES[firmware_id]
    assert len(places) >= 35

    receipt = json.loads(inputs_path.read_text())
    assert receipt
    for rel, digest in receipt.items():
        file_path = ROOT / rel
        assert file_path.is_file(), f'missing receipt file {rel}'
        assert sha256(file_path.read_bytes()).hexdigest() == digest


@pytest.mark.parametrize('firmware_id', ('xt4-212', 'xt3-511'))
def test_firmware_image_walk_matches_menu_tree_and_places(tmp_path, firmware_id):
    try:
        tables = _ImageTables(firmware_id)
    except (OSError, ValueError, KeyError, FileNotFoundError) as error:
        pytest.skip(f'{firmware_id} firmware image unavailable: {error}')

    out_dir = tmp_path / firmware_id
    inputs_path = tmp_path / f'{firmware_id}.inputs.json'
    target_path = ROOT / 'decomp/mods/targets' / f'{firmware_id}.json'
    result = _run_generator(out_dir, target_path, inputs_path)
    assert result.returncode == 0, result.stderr
    defines, places, _ = _read_header((out_dir / 'fm_stock_menu_xp4_facts.h').read_text())

    # Tabs: every captured tab exists in key_list, matches table_array[id], and has expected MOVIE root shape.
    seen_tabs = set()
    for tab in tables.tree['tabs']:
        if tab.get('index') is None:
            continue
        key = tab['tab_key']
        if key in seen_tabs:
            continue
        seen_tabs.add(key)
        assert key in tables.roots, f"{firmware_id}: tab {tab['tab']!r} key {key} missing from key_list"
        hdr, rows = tables.rows(tables.roots[key])
        assert tables.array_entry(hdr['id']) == hdr['addr']
        expected_rows = tab['row_count']
        if tab['tab'] == 'SET UP':
            assert len(rows) in (expected_rows, expected_rows - 1)
        else:
            assert len(rows) == expected_rows, f"{firmware_id}: tab {tab['tab']!r} row count mismatch"

    rec_parent = tables.header(tables.roots[defines['FM_STOCK_MENU_XP4_REC_TAB_KEY']])['parent']
    movie_parent = tables.header(tables.roots[defines['FM_STOCK_MENU_XP4_MOVIE_TAB_KEY']])['parent']
    assert (movie_parent != rec_parent) is EXPECTED_SEPARATE_MOVIE[firmware_id]

    # Nodes: every non-mod captured node matches the exact row_key in the image.
    checked_nodes = 0
    for node in tables.tree['nodes']:
        if (node.get('label') in MOD_ROWS
                or (node['path_labels'] and node['path_labels'][0] in MOD_ROWS)
                or node.get('row_key', 0) >= MOD_ROW_KEY):
            continue
        cur = tables.roots[node['tab_key']]
        for step in node['path'][:-1]:
            _, rlist = tables.rows(cur)
            cur = rlist[step][1]
            assert cur != 0
        _, rlist = tables.rows(cur)
        ridx = node['path'][-1]
        assert ridx < len(rlist), f"{firmware_id}: out-of-bounds node {node['id']}"
        assert rlist[ridx][0] == node['row_key'], f"{firmware_id}: row_key mismatch at {node['id']}"
        checked_nodes += 1
    assert checked_nodes > 550

    # Places: every emitted anchor resolves in the image to a real row/tab.
    page_kinds = defines['FM_STOCK_MENU_XP4_PAGE_KINDS']
    for place_name, tab_key, depth, keys in places:
        assert tab_key in tables.roots, f'{firmware_id}: {place_name} tab_key {tab_key:#x} not in key_list'
        tab_addr = tables.roots[tab_key]
        if depth == 0:
            hdr = tables.header(tab_addr)
            assert hdr['parent'] != 0
            _, parent_rows = tables.rows(hdr['parent'])
            assert any(child == tab_addr for _, child in parent_rows), f'{firmware_id}: {place_name} not in parent'
            continue
        cur = tab_addr
        for step_key in keys[:-1]:
            _, rlist = tables.rows(cur)
            matches = [child for key, child in rlist if key == step_key]
            assert len(matches) == 1 and matches[0] != 0, f'{firmware_id}: {place_name} broken prefix {step_key:#x}'
            cur = matches[0]
        _, rlist = tables.rows(cur)
        matches = [child for key, child in rlist if key == keys[-1]]
        assert len(matches) == 1, f'{firmware_id}: {place_name} missing leaf key {keys[-1]:#x}'
        leaf = matches[0]
        if leaf != 0:
            leaf_hdr, leaf_rows = tables.rows(leaf)
            if leaf_rows and ((1 << leaf_hdr['kind']) & page_kinds):
                assert isinstance(leaf_hdr['id'], int)


def _classify_child(tables, child_addr, page_kinds, stock_only_set):
    if not child_addr:
        return 'COMMAND'
    hdr, rows = tables.rows(child_addr)
    if not rows or hdr['property'] in stock_only_set:
        return 'COMMAND'
    is_page_kind = hdr['kind'] < 31 and ((1 << hdr['kind']) & page_kinds) != 0
    if is_page_kind and any(gc for _, gc in rows):
        recs = tables.records(child_addr, len(rows))
        if any(rec[1] != 0 for rec in recs):
            return 'COMMAND'
        return 'PAGE'
    return 'SETTING'


@pytest.mark.parametrize('firmware_id', ('xt4-212', 'xt3-511'))
def test_firmware_image_stock_only_list_classification(tmp_path, firmware_id):
    try:
        tables = _ImageTables(firmware_id)
    except (OSError, ValueError, KeyError, FileNotFoundError) as error:
        pytest.skip(f'{firmware_id} firmware image unavailable: {error}')

    out_dir = tmp_path / firmware_id
    inputs_path = tmp_path / f'{firmware_id}.inputs.json'
    target_path = ROOT / 'decomp/mods/targets' / f'{firmware_id}.json'
    result = _run_generator(out_dir, target_path, inputs_path)
    assert result.returncode == 0, result.stderr
    defines, _, stock_only_props = _read_header((out_dir / 'fm_stock_menu_xp4_facts.h').read_text())
    page_kinds = defines['FM_STOCK_MENU_XP4_PAGE_KINDS']
    stock_only_set = set(stock_only_props)

    by_path = {}
    for node in tables.tree['nodes']:
        if (node.get('label') in MOD_ROWS
                or (node['path_labels'] and node['path_labels'][0] in MOD_ROWS)
                or node.get('row_key', 0) >= MOD_ROW_KEY):
            continue
        by_path[(node['tab'], tuple(node['path_labels']))] = node

    def child_of(tab, path_labels):
        node = by_path[(tab, path_labels)]
        cur = tables.roots[node['tab_key']]
        for step in node['path'][:-1]:
            _, rlist = tables.rows(cur)
            cur = rlist[step][1]
        _, rlist = tables.rows(cur)
        return rlist[node['path'][-1]][1]

    # Stock-only lists must classify as COMMAND.
    command_paths = [
        ('SET UP', ('USER SETTING', 'FORMAT')),
        ('SET UP', ('USER SETTING', 'RESET')),
        ('AF/MF', ('FACE/EYE DETECTION SETTING',)),
        ('AF/MF', ('AF RANGE LIMITER',)),
    ]
    if firmware_id == 'xt3-511':
        command_paths.append(('MOVIE', ('FACE/EYE DETECTION SETTING',)))
    expected_stock_only_tables = set()
    for tab, path_labels in command_paths:
        child = child_of(tab, path_labels)
        assert _classify_child(tables, child, page_kinds, stock_only_set) == 'COMMAND', (
            f'{firmware_id}: {tab} > {path_labels} must be COMMAND'
        )
        expected_stock_only_tables.add(child)

    # Control rows retain SETTING or PAGE classification.
    setting_paths = [
        ('I.Q.', ('WHITE BALANCE',)),
        ('I.Q.', ('FILM SIMULATION',)),
        ('SET UP', ('BUTTON/DIAL SETTING', 'LOCK', 'FUNCTION SELECTION', 'FORMAT')),
        ('SET UP', ('BUTTON/DIAL SETTING', 'LOCK', 'FUNCTION SELECTION', 'RESET')),
        ('SET UP', ('BUTTON/DIAL SETTING', 'LOCK', 'FUNCTION SELECTION', 'FACE/EYE DETECTION SETTING')),
    ]
    distortion_tab = 'I.Q.' if firmware_id == 'xt4-212' else 'SHOOTING'
    setting_paths.append((distortion_tab, ('MOUNT ADAPTOR SETTING', 'LENS 1', 'DISTORTION CORRECTION')))
    for tab, path_labels in setting_paths:
        child = child_of(tab, path_labels)
        assert _classify_child(tables, child, page_kinds, stock_only_set) == 'SETTING', (
            f'{firmware_id}: {tab} > {path_labels} must be SETTING'
        )

    for tab, path_labels in (
        ('SET UP', ('USER SETTING',)),
        ('SET UP', ('SCREEN SET-UP',)),
        ('SET UP', ('BUTTON/DIAL SETTING',)),
        ('SHOOTING', ('DRIVE SETTING',)),
    ):
        child = child_of(tab, path_labels)
        assert _classify_child(tables, child, page_kinds, stock_only_set) == 'PAGE', (
            f'{firmware_id}: {tab} > {path_labels} must be PAGE'
        )

    # Walk all roots (REC, MOVIE, PLAYBACK): verify row-choice rule & zero property collisions.
    top_roots = sorted({
        tables.header(tables.roots[t['tab_key']])['parent']
        for t in tables.tree['tabs']
        if t.get('index') is not None
    })
    visited = set()
    row_choice_tables = []
    stock_only_hits = []

    def walk(addr, parent_is_tab_table):
        if addr in visited:
            return
        visited.add(addr)
        hdr, rl = tables.rows(addr)
        if hdr['property'] in stock_only_set:
            stock_only_hits.append((addr, hdr['property']))
        if not parent_is_tab_table and hdr['parent'] != 0 and rl and ((1 << hdr['kind']) & page_kinds):
            if any(gc for _, gc in rl):
                recs = tables.records(addr, len(rl))
                if any(rec[1] != 0 for rec in recs):
                    assert hdr['property'] != 9, f'{firmware_id}: submenu page prop=9 had word[1]!=0 at {addr:#x}'
                    row_choice_tables.append((addr, hdr['property']))
        for _, ch in rl:
            if ch:
                walk(ch, hdr['parent'] == 0)

    for root_addr in top_roots:
        walk(root_addr, False)

    assert len(row_choice_tables) == EXPECTED_ROW_CHOICE_TABLE_COUNT[firmware_id]
    assert {prop for _, prop in row_choice_tables} == EXPECTED_ROW_CHOICE_PROPERTIES[firmware_id]

    if firmware_id == 'xt4-212':
        # Movie root holds its own AF/MF FACE/EYE DETECTION (0x3d3) and AF RANGE LIMITER (0x561).
        movie_hits = [addr for addr, prop in row_choice_tables if prop in (0x3d3, 0x561)]
        assert len(movie_hits) == 3  # still 0x561, movie 0x561, movie 0x3d3
        for addr in movie_hits:
            assert _classify_child(tables, addr, page_kinds, stock_only_set) == 'COMMAND'
        # Every stock-only property hit is one of the 4 captured tables plus movie AF RANGE LIMITER (0x561).
        unexpected = {addr for addr, prop in stock_only_hits if addr not in expected_stock_only_tables and prop != 0x561}
        assert not unexpected, f'{firmware_id}: unexpected stock-only property collisions: {unexpected}'
        assert sum(1 for _, prop in stock_only_hits if prop == 0x561) == 2
    else:
        unexpected = {addr for addr, _ in stock_only_hits if addr not in expected_stock_only_tables}
        assert not unexpected, f'{firmware_id}: unexpected stock-only property collisions: {unexpected}'


def test_resolve_stock_only_properties_refusals():
    gen = runpy.run_path(str(GENERATOR))
    resolve = gen['_resolve_stock_only_properties']
    stock_input_error = gen['StockInputError']

    base = [
        {'tab': 'SET UP', 'path_labels': ['USER SETTING', 'FORMAT'], 'child_has_rows': True, 'property': 0x102},
        {'tab': 'SET UP', 'path_labels': ['USER SETTING', 'RESET'], 'child_has_rows': True, 'property': 0x135},
        {'tab': 'AF/MF', 'path_labels': ['FACE/EYE DETECTION SETTING'], 'child_has_rows': True, 'property': 0x3d2},
        {'tab': 'AF/MF', 'path_labels': ['AF RANGE LIMITER'], 'child_has_rows': True, 'property': 0x561},
    ]
    assert resolve(base, 'test-xp4') == [0x102, 0x135, 0x3d2, 0x561]

    # Missing required FORMAT
    with pytest.raises(stock_input_error, match='FORMAT'):
        resolve(base[1:], 'test-xp4')

    # Non-int / missing property
    bad_prop = [dict(base[0], property='0x102'), *base[1:]]
    with pytest.raises(stock_input_error, match='property'):
        resolve(bad_prop, 'test-xp4')

    # child_has_rows is False
    bad_rows = [dict(base[0], child_has_rows=False), *base[1:]]
    with pytest.raises(stock_input_error, match='rows'):
        resolve(bad_rows, 'test-xp4')

    # Ambiguous duplicate node
    with pytest.raises(stock_input_error, match='ambiguous'):
        resolve([*base, dict(base[0])], 'test-xp4')


def test_generator_refuses_invalid_inputs(tmp_path):
    # Non-XP4 firmware
    x70_target = ROOT / 'decomp/mods/targets/x70-110.json'
    res = _run_generator(tmp_path / 'x70', x70_target, tmp_path / 'x70.inputs.json')
    assert res.returncode == 78
    assert json.loads(res.stderr)['kind'] == 'target-input'

    # Tampered firmware_sha256
    xt4 = json.loads((ROOT / 'decomp/mods/targets/xt4-212.json').read_text())
    xt4_bad_sha = dict(xt4, firmware_sha256='0' * 64)
    bad_sha_path = tmp_path / 'bad_sha.json'
    bad_sha_path.write_text(json.dumps(xt4_bad_sha))
    res = _run_generator(tmp_path / 'bad_sha', bad_sha_path, tmp_path / 'bad_sha.inputs.json')
    assert res.returncode == 78
    assert json.loads(res.stderr)['kind'] == 'target-input'

    # Missing menu_layout
    xt4_no_layout = {k: v for k, v in xt4.items() if k != 'menu_layout'}
    no_layout_path = tmp_path / 'no_layout.json'
    no_layout_path.write_text(json.dumps(xt4_no_layout))
    res = _run_generator(tmp_path / 'no_layout', no_layout_path, tmp_path / 'no_layout.inputs.json')
    assert res.returncode == 78
    assert json.loads(res.stderr)['kind'] == 'target-input'

    # Unregistered firmware id
    unknown = tmp_path / 'unknown.json'
    unknown.write_text(json.dumps({'firmware': 'no-such-body-999', 'firmware_sha256': '0' * 64}))
    res = _run_generator(tmp_path / 'unknown', unknown, tmp_path / 'unknown.inputs.json')
    assert res.returncode == 78
    assert json.loads(res.stderr)['kind'] == 'target-input'


def test_no_raw_addresses_or_decomp_names_in_xp4_sources():
    forbidden = re.compile(r'\b(?:FUN|DAT)_[0-9a-fA-F]{6,}\b')
    checked = [HERE / 'provider.c', HERE / 'include/fm_stock_menu_xp4_provider.h']
    for path in checked:
        text = path.read_text()
        assert not forbidden.search(text), f'raw symbol name found in {path}'
        assert not re.search(r'0x[0-9a-fA-F]{7,}', text), f'hardcoded body address found in {path}'
