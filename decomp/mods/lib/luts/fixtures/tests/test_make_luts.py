"""The LUT fixture tree: a valid card layout, prepared pairs that bind, order.

The generator (`../make_luts.py`) is shared with the catalog's native test and
the picker tests; this check keeps it honest without a camera or build.
"""
import importlib.util
import json
from pathlib import Path
import re
import struct
import zlib

FIXTURES = Path(__file__).resolve().parents[1]
_spec = importlib.util.spec_from_file_location('make_luts', FIXTURES / 'make_luts.py')
make_luts = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(make_luts)

NAME_83 = re.compile(r'^[A-Z0-9_]{1,8}(\.[A-Z0-9]{3})?$')
NODES = 17 ** 3


def test_tree_covers_root_and_three_groups():
    tree = make_luts.files()
    groups = set()
    stems = set()
    for path in tree:
        assert path.startswith('FUJIMOD/LUTS/'), path
        parts = path[len('FUJIMOD/LUTS/'):].split('/')
        assert len(parts) in (1, 2), path
        for name in parts:
            assert NAME_83.match(name), path
        if len(parts) == 2:
            groups.add(parts[0])
        stems.add((parts[0] if len(parts) == 2 else '', parts[-1].split('.')[0]))
    assert groups == {'PRINT', 'CREATIVE', 'MYLUTS'}
    assert any(stem[0] == '' for stem in stems)
    assert len(stems) >= 20
    expected = make_luts.expected()
    assert len(expected) == len(stems)
    assert sum(1 for row in expected if row['status'] == make_luts.STATUS['READY']) >= 12


def test_prepared_pairs_are_valid_card_film_pairs():
    tree = make_luts.files()
    pairs = 0
    for path in tree:
        if not path.endswith(('.JSN', '.JS4')):
            continue
        document = tree[path]
        companion_path = path[:-4] + ('.LUT' if path.endswith('.JSN') else '.LU4')
        if json.loads(document).get('mode') == 'hardware':
            # A hardware document is the whole recipe: no companion is needed.
            assert companion_path not in tree or not tree[companion_path].startswith(b'FML1')
            continue
        if companion_path not in tree:
            continue                    # a document without its pair is a case
        companion = tree[companion_path]
        magic, film_crc, nodes_crc, count = struct.unpack_from('<4sIII', companion)
        nodes = companion[16:]
        assert magic == b'FML1', path
        assert film_crc == zlib.crc32(document), path
        assert count == NODES and len(nodes) == NODES * 4, path
        assert nodes_crc == zlib.crc32(nodes), path
        pairs += 1
    assert pairs >= 12


def test_still_modes_are_the_documented_ones():
    tree = make_luts.files()
    root = 'FUJIMOD/LUTS'

    # hardware: three channel curves, a live fit, and a companion file that is
    # not a valid FML1 table (the catalog must ignore it).
    hardware = json.loads(tree[f'{root}/ZEBRA.JSN'])
    assert hardware['mode'] == 'hardware'
    assert set(hardware['tone_curve']) == {'red', 'green', 'blue'}
    assert tree[f'{root}/ZEBRA.LUT'] == b'not a companion\n'
    assert hardware['live']['matrix'] == make_luts.MATRIX

    # still-n: the same curve geometry on both DR bases, both pairs binding.
    for extension in ('JSN', 'JS4'):
        still = json.loads(tree[f'{root}/WARMSTL.{extension}'])
        assert still['mode'] == 'still-n'
        assert still['matrix'] == make_luts.MATRIX
        for channel in ('red', 'green', 'blue'):
            curve = still['tone_curve'][channel]
            assert curve['widths'] == make_luts.WIDTHS
            assert len(curve['points']) == 28
            assert curve['points'] == sorted(curve['points'])
            assert min(curve['points']) >= 0 and max(curve['points']) <= 16383
    assert f'{root}/WARMSTL.LUT' in tree and f'{root}/WARMSTL.LU4' in tree

    # A still-n document without its companion, and a document whose mode the
    # engine does not know (its pair still binds).
    assert f'{root}/VIOLET.LUT' not in tree
    assert json.loads(tree[f'{root}/VIOLET.JSN'])['mode'] == 'still-n'
    unknown = json.loads(tree[f'{root}/XENON.JSN'])
    assert unknown['mode'] not in ('residual', 'still-n', 'hardware')
    assert f'{root}/XENON.LUT' in tree

    # The catalog reads a document in one 4 KiB card buffer.
    for name in ('ZEBRA.JSN', 'WARMSTL.JSN', 'WARMSTL.JS4', 'VIOLET.JSN', 'XENON.JSN'):
        assert len(tree[f'{root}/{name}']) < 4096, name


def test_cube_cases_are_the_documented_ones():
    tree = make_luts.files()
    roll = tree['FUJIMOD/LUTS/ROLL1D.CUB'].decode('ascii')
    assert 'LUT_1D_SIZE' in roll and 'LUT_3D_SIZE' not in roll
    big = tree['FUJIMOD/LUTS/BIG129.CUB'].decode('ascii')
    assert 'LUT_3D_SIZE 129' in big
    junk = tree['FUJIMOD/LUTS/JUNK.CUB']
    assert b'LUT_3D_SIZE' not in junk
    scan = tree['FUJIMOD/LUTS/SCAN.CUB'].decode('ascii')
    assert 'INPUT' not in scan and 'F-LOG' not in scan and '709' not in scan
    log_c3 = tree['FUJIMOD/LUTS/LOGC3.CUB'].decode('ascii')
    assert '# INPUT LOG C3' in log_c3


def test_expected_order_and_names():
    rows = make_luts.expected()
    keys = [(0 if not row['group'] else 1, row['group'].upper(), row['name'].upper(), row['path'].upper())
            for row in rows]
    assert keys == sorted(keys)
    by_path = {row['path']: row for row in rows}
    assert by_path['K2383']['short'] == '2383'
    assert by_path['CREATIVE\\AMBER']['short'] == 'AMBR'      # the JSN's own short
    assert by_path['CREATIVE\\BLUEHR']['short'] == 'BLUE'
    assert by_path['SCAN']['status'] == make_luts.STATUS['INPUT_NEEDED']
    assert by_path['COAST']['bases'] == 3                    # DR100 and DR400 pairs
    root = make_luts.expected(include_groups=False)
    assert all(not row['group'] for row in root)
    assert len(root) < len(rows)


def test_generator_is_deterministic_and_writes_the_same_tree(tmp_path):
    first = make_luts.files()
    second = make_luts.files()
    assert first == second
    written = make_luts.write(tmp_path)
    assert written == first
    for path, data in first.items():
        assert (tmp_path / path).read_bytes() == data, path
