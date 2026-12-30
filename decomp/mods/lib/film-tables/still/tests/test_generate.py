"""The film tables generator: the tables each selection gets, and the C."""
import hashlib
import json

import numpy as np
import pytest

from decomp.mods.lib.film_tables.still import generate
from tools.firmware_registry import ROOT

RGB = dict(layout='rgb', grid=17)
# Every EXR Processor II release body (tools/release/bodies.json) develops its ported films with one composed table walk: the toe, the
# film, COLOR, the color-chrome law and the conversion to sRGB, and no color-space pass behind it.
# X-Processor 4 develops its films through stock's own color block, so the X-T4 has no composed table.
# The X-E5 (X-Processor 5) has stock's own films alone: its release leaves FILM SIMULATIONS out.
RELEASE = tuple(body['firmware'] for body in json.loads((ROOT / 'tools/release/bodies.json').read_text())['bodies']
                if body['firmware'] not in ('xt4-212', 'xe5-112'))
NO_CHANGE = 1024 | 512 << 11 | 1024 << 21      # lib/lut3d LUT3D_RGB_NODE(512, 1024, 1024)


def test_the_identity_is_no_change():
    assert (generate.identity() == NO_CHANGE).all() and generate.identity().size == 17 ** 3


def test_selections():
    assert generate.tables(['film-sims'], 'x30-103') == {}
    test = generate.tables(['film-sims', 'film-tables-test'], 'x30-103')
    assert sorted(test) == [14, 16] and (test[16][0] == generate.identity()).all()
    assert (test[14][0] != generate.identity()).sum() > 300 and test[14][1] == 'table-then-color'
    xpp = generate.tables(['film-sims', 'film-tables-test'], 'xt20-211')
    assert xpp[14][1:3] == ('per-color-level', (128, 154))
    assert np.array_equal(xpp[14][0][:17 ** 3], test[14][0])
    assert np.array_equal(xpp[14][0][17 ** 3:], generate.identity())
    assert xpp[16][1] == 'curves-then-table'


def test_c_output(tmp_path):
    generate.write(tmp_path / 'none', ['film-sims'], 'x30-103')
    assert '#define FILM_TABLES_COUNT 0' in (tmp_path / 'none/film_tables.generated.h').read_text()
    generate.write(tmp_path / 'test', ['film-tables-test'], 'x30-103')
    assert '#define FILM_TABLES_HAS_TABLE_THEN_COLOR 1' in (tmp_path / 'test/film_tables.generated.h').read_text()
    c = (tmp_path / 'test/film_tables.generated.c').read_text()
    assert c.count(f'0x{NO_CHANGE:08x}u') >= 17 ** 3 and '{14u, film_014, 0u, 0, 0u, 17u, 0, 0, 0, 0, 0u},' in c
    assert '{16u, film_016, 0u, 0, 0u, 17u, 0, 0, 0, 0, 0u},' in c


@pytest.mark.parametrize('body', RELEASE)
def test_no_release_body_plans_a_buffer_for_a_table_then_color_table(tmp_path, body):
    generate.write(tmp_path, ['film-sims'], body)
    assert '#define FILM_TABLES_HAS_TABLE_THEN_COLOR 0' in (tmp_path / 'film_tables.generated.h').read_text()


def shipped(tmp_path, monkeypatch, name, data, provenance, *, body='xe2s-111'):
    path = tmp_path / name
    path.write_bytes(data)
    generate.sidecar(path).write_text(json.dumps(provenance))
    tables = tmp_path / 'tables.json'
    tables.write_text(json.dumps({'bodies': {body: {str(provenance['id']): str(path)}}}))
    monkeypatch.setattr(generate, 'TABLES', tables)
    return path


def test_direct_reader_resolves_a_selected_lfs_pointer_before_hashing(tmp_path, monkeypatch):
    data = generate.identity().tobytes()
    digest = hashlib.sha256(data).hexdigest()
    pointer = f'version https://git-lfs.github.com/spec/v1\noid sha256:{digest}\nsize {len(data)}\n'.encode()
    path = shipped(tmp_path, monkeypatch, 'selected.table.bin', pointer,
                   dict(id=15, sha256=digest, order='table-then-color', **RGB))
    monkeypatch.setattr(generate, 'ROOT', tmp_path)
    requested = []

    def restore(name, *, root):
        requested.append((name, root))
        path.write_bytes(data)
        return path

    monkeypatch.setattr(generate.checked_inputs, 'request_lfs', restore)
    assert not generate.tables(['film-sims'], 'other-body')
    assert np.array_equal(generate.tables(['film-sims'], 'xe2s-111')[15][0], generate.identity())
    assert requested == [(path.name, tmp_path)]


def test_a_short_table_file_refuses(tmp_path, monkeypatch):
    shipped(tmp_path, monkeypatch, 'short.table.bin', bytes(100),
            dict(id=15, sha256=hashlib.sha256(bytes(100)).hexdigest(), order='table-then-color', **RGB))
    with pytest.raises(ValueError, match='not 4913'):
        generate.tables(['film-sims'], 'xe2s-111')


def test_a_zstd_table_file_is_read_decompressed_on_its_body_only(tmp_path, monkeypatch):
    from compression import zstd
    data = zstd.compress(generate.test_shift().astype('<u4').tobytes())
    shipped(tmp_path, monkeypatch, 'eterna.table.bin.zst', data,
            dict(id=14, sha256=hashlib.sha256(data).hexdigest(), order='color-then-table', **RGB))
    words, order, levels, rgb, _ = generate.tables(['film-sims'], 'xe2s-111')[14]
    assert np.array_equal(words, generate.test_shift()) and order == 'color-then-table' and levels == () and rgb == 17
    assert generate.tables(['film-sims'], 'x30-103') == {}
    generate.write(tmp_path / 'out', ['film-sims'], 'xe2s-111')
    packed_size = len(generate.pack(generate.test_shift()))
    assert f'{{14u, 0, 1u, 0, 0u, 17u, 0, 0, 0, packed_014, {packed_size}u}},' in (tmp_path / 'out/film_tables.generated.c').read_text()


def test_a_per_color_level_table_holds_one_table_per_level(tmp_path, monkeypatch):
    words = np.concatenate([generate.identity(), generate.test_shift()])
    data = words.astype('<u4').tobytes()
    side = dict(id=17, sha256=hashlib.sha256(data).hexdigest(), order='per-color-level', levels=[128, 154], **RGB)
    path = shipped(tmp_path, monkeypatch, 'nostalgic.table.bin', data, side)
    found, order, levels, _, _ = generate.tables(['film-sims'], 'xe2s-111')[17]
    assert np.array_equal(found, words) and order == 'per-color-level' and levels == (128, 154)
    generate.write(tmp_path / 'out', ['film-sims'], 'xe2s-111')
    c = (tmp_path / 'out/film_tables.generated.c').read_text()
    assert 'static const unsigned char levels_017[2] = {128, 154};' in c and f'film_017[{2 * 17 ** 3}]' in c
    assert '{17u, film_017, 2u, levels_017, 2u, 17u, 0, 0, 0, 0, 0u},' in c
    generate.sidecar(path).write_text(json.dumps(dict(side, levels=[128])))
    with pytest.raises(ValueError, match='words'):
        generate.tables(['film-sims'], 'xe2s-111')
    generate.sidecar(path).write_text(json.dumps({k: v for k, v in side.items() if k != 'levels'}))
    with pytest.raises(ValueError, match='levels'):
        generate.tables(['film-sims'], 'xe2s-111')


def test_a_curves_then_table_file_holds_three_curves_and_at_most_one_table(tmp_path, monkeypatch):
    curves = np.stack([np.linspace(0, 16383, 257), np.linspace(0, 16000, 257), np.linspace(100, 16383, 257)])
    head = np.rint(curves).astype('<u2').tobytes() + b'\0\0'
    later = np.full(17 ** 3, 1024 | 512 << 11 | 1024 << 21, '<u4').tobytes()
    plain = dict(id=17, order='curves-then-table', layout='rgb', grid=17)
    bank = dict(axis=18455, below=19204, above=12686, strength=-96, luma_knots=[0, 40, 200], chroma_knots=[30, 100],
                luma_offsets=[0, -475, -267, 0], luma_gains=[256, 256, 223, 14], chroma_offsets=[0, 0, 0],
                chroma_gains=[256, 256, 256])
    for data, nodes, side in ((head + later, 'film_017', dict(plain, bank=bank)), (head, '0', plain)):
        path = shipped(tmp_path, monkeypatch, 'nostalgic.table.bin', data, dict(side, sha256=hashlib.sha256(data).hexdigest()))
        words, order, levels, rgb, found = generate.tables(['film-sims'], 'xe2s-111')[17]
        assert order == 'curves-then-table' and rgb == 17 and levels == () and words.size == (17 ** 3 if nodes != '0' else 0)
        assert np.array_equal(found[0], np.rint(curves)) and found[1] == side.get('bank')
        generate.write(tmp_path / 'out', ['film-sims'], 'xe2s-111')
        c = (tmp_path / 'out/film_tables.generated.c').read_text()
        assert 'static const unsigned short curves_017[3][257] = {' in c
        assert ('bank_017 = {18455, 19204, 12686, -96, {0, 40, 200}, {30, 100}, {0, -475, -267, 0}, '
                '{256, 256, 223, 14}, {0, 0, 0}, {256, 256, 256}};' in c) == (nodes != '0')
        packed = f'packed_017, {len(generate.pack(words))}u' if words.size else '0, 0u'
        bank_name = '&bank_017' if words.size else '0'
        assert f'{{17u, 0, 3u, 0, 0u, 17u, curves_017, {bank_name}, 0, {packed}}},' in c
    short = head + later[:-4]
    generate.sidecar(path).write_text(json.dumps(dict(side, sha256=hashlib.sha256(short).hexdigest())))
    path.write_bytes(short)
    with pytest.raises(ValueError, match='words'):
        generate.tables(['film-sims'], 'xe2s-111')
    path.write_bytes(head[:100])
    generate.sidecar(path).write_text(json.dumps(dict(side, sha256=hashlib.sha256(head[:100]).hexdigest())))
    with pytest.raises(ValueError, match='three curves'):
        generate.tables(['film-sims'], 'xe2s-111')


def test_native_color_profile_pair_keeps_both_stages_and_the_post_table(tmp_path, monkeypatch):
    donor, _, (profile, source, inverse) = generate.profile_fixture()
    nodes = generate.identity().astype('<u4')
    raw = b''.join(curves.tobytes() + bytes(2) for curves in (donor, source, inverse)) + nodes.tobytes()
    sidecar = dict(id=16, sha256=hashlib.sha256(raw).hexdigest(),
                   order='curves-then-table', profile_pair=profile, **RGB)
    path = shipped(tmp_path, monkeypatch, 'bleach.table.bin', raw, sidecar, body='xt20-211')
    words, order, levels, grid, curves = generate.tables([], 'xt20-211')[16]
    np.testing.assert_array_equal(words, nodes)
    assert (order, levels, grid) == ('curves-then-table', (), 17)
    np.testing.assert_array_equal(curves[2][1], source)
    np.testing.assert_array_equal(curves[2][2], inverse)
    generate.write(tmp_path / 'out', [], 'xt20-211')
    c = (tmp_path / 'out/film_tables.generated.c').read_text()
    assert '{16u, film_016, 3u, 0, 0u, 17u, curves_016, 0, &profile_016, 0, 0u},' in c

    shortened = raw[:-4]
    path.write_bytes(shortened)
    sidecar['sha256'] = hashlib.sha256(shortened).hexdigest()
    generate.sidecar(path).write_text(json.dumps(sidecar))
    with pytest.raises(ValueError, match='words'):
        generate.tables([], 'xt20-211')


def test_a_table_lies_over_the_rgb_cube_at_17_nodes(tmp_path, monkeypatch):
    data = generate.test_shift().astype('<u4').tobytes()
    side = dict(id=18, sha256=hashlib.sha256(data).hexdigest(), order='color-then-table', **RGB)
    path = shipped(tmp_path, monkeypatch, 'reala.table.bin', data, side)
    assert generate.tables(['film-sims'], 'xe2s-111')[18][3] == 17
    generate.write(tmp_path / 'out', ['film-sims'], 'xe2s-111')
    packed_size = len(generate.pack(generate.test_shift()))
    assert f'{{18u, 0, 1u, 0, 0u, 17u, 0, 0, 0, packed_018, {packed_size}u}},' in (tmp_path / 'out/film_tables.generated.c').read_text()
    generate.sidecar(path).write_text(json.dumps(dict(side, order='table-then-color')))
    generate.write(tmp_path / 'out', ['film-sims'], 'xe2s-111')
    assert '{18u, film_018, 0u, 0, 0u, 17u, 0, 0, 0, 0, 0u},' in (tmp_path / 'out/film_tables.generated.c').read_text()
    for other in (dict(layout='ycc'), dict(grid=9), dict(layout=None, grid=None)):
        generate.sidecar(path).write_text(json.dumps(dict(side, **other)))
        with pytest.raises(ValueError, match='RGB cube'):
            generate.tables(['film-sims'], 'xe2s-111')


def test_a_table_without_its_color_order_refuses(tmp_path, monkeypatch):
    data = generate.identity().astype('<u4').tobytes()
    shipped(tmp_path, monkeypatch, 'eterna.table.bin', data, dict(id=14, sha256=hashlib.sha256(data).hexdigest(), **RGB))
    with pytest.raises(ValueError, match='order'):
        generate.tables(['film-sims'], 'xe2s-111')


def test_a_table_that_differs_from_its_sidecar_refuses(tmp_path, monkeypatch):
    data = generate.identity().astype('<u4').tobytes()
    shipped(tmp_path, monkeypatch, 'eterna.table.bin', data, dict(id=14, sha256=hashlib.sha256(b'other').hexdigest()))
    with pytest.raises(ValueError, match='differ'):
        generate.tables(['film-sims'], 'xe2s-111')


# SHA-256 of each X-T20 film's node words and curves, computed from the X100VI 1.31 update and the port's recipes.
XT20_TABLES = {16: '6914832c08528d4bd029ab13692692bfb5433b3933e2c229d8b3fa2fee893d94',
               17: 'a31026449681f47a9819136b90e5f62234e1d5787ef449b6eb03d6b8fd7d3c29',
               18: '9bbecb3159cf8870b0afe030ec384e553b3465499bc4afa905a7a0b26c21871b'}


def test_xt20_tables_are_computed_from_the_x100vi_and_the_ports_recipes():
    body = 'xt20-211'
    selection = ['film-sims', 'card-films']
    found = generate.tables(selection, body)
    assert {film: (order, levels) for film, (_, order, levels, _, _) in found.items()} == {
        16: ('curves-then-table', ()),
        17: ('per-color-level', (102, 109, 115, 122, 128, 134, 141, 147, 154)),
        18: ('curves-then-table', ()),
    }
    for film, (words, _, levels, grid, curves) in found.items():
        assert grid == 17 and words.shape == (17 ** 3 * max(1, len(levels)),)
        assert (curves is not None and len(curves) == 3) == (film in (16, 18))
        parts = [words.astype('<u4'), *([curves[0], *curves[2][1:]] if curves else [])]
        assert hashlib.sha256(b''.join(part.tobytes() for part in parts)).hexdigest() == XT20_TABLES[film]
    assert generate.srgb_films(selection, body) == []
    assert generate.toe_films(selection, body) == []
    assert generate.law_films(selection, body) == []


@pytest.mark.parametrize('body', RELEASE)
def test_every_release_body_folds_its_films_into_one_table(body):
    """target_libs links the still pass on the body, and its films carry the toe and the conversion in the table."""
    selected = json.loads((ROOT / 'decomp/mods/lib/film-tables/lib.json').read_text())['target_libs']
    assert selected.get(body) == ['film-tables/still'], body
    assert generate.listed_tables(body), body
    assert generate.toe_films(['film-sims'], body) == generate.srgb_films(['film-sims'], body), body


@pytest.mark.parametrize('body', RELEASE)
def test_every_film_developing_working_codes_takes_its_conversion_from_its_table(tmp_path, body):
    from decomp.mods.lib.films import generate as films_generate

    found = generate.tables(['film-sims'], body)
    assert found and set(found) <= {14, 15, 16, 17, 18, 20, 21, 22, 23}
    assert all(words.shape == (rgb ** 3 * max(1, len(levels)),) or (curves is not None and not words.size)
               for words, _, levels, rgb, curves in found.values())
    films_generate.generate(tmp_path / body, body)
    profiles = {p['enum']: p for p in json.loads((tmp_path / body / 'film-provenance.json').read_text())['profiles']
                if 'source_enum' in p}
    # No still reaches the color-space pass: every film that develops working codes at COLOR SPACE sRGB takes
    # its conversion from its composed table (the others develop their sRGB recipe there).
    working = {film for film, p in profiles.items()
               if 'still_working' in p and p['name'] not in films_generate.STILL_SRGB_DIRECT}
    assert working and working <= set(generate.srgb_films(['film-sims'], body))


def test_srgb_in_table_films(tmp_path, monkeypatch):
    """tables.json's srgb_in_table and built_in_law films reach the header's macros; a film with no file gets a
    row with no nodes; a film whose table is not over the RGB cube, or a law film outside the list, refuses."""
    assert generate.srgb_films(['film-sims'], 'xe2s-111') == [14, 15, 16, 17, 18]
    assert generate.law_films(['film-sims'], 'xe2s-111') == [18]
    generate.write(tmp_path / 'out', ['film-sims'], 'xe2s-111')
    header = (tmp_path / 'out/film_tables.generated.h').read_text()
    assert generate.toe_films(['film-sims'], 'xe2s-111') == [14, 15, 16, 17, 18]
    assert '#define FILM_TABLES_COUNT 5' in header
    assert '#define FILM_TABLES_SRGB(film) ((film) == 14u || (film) == 15u || (film) == 16u || (film) == 17u || (film) == 18u)' in header
    assert '#define FILM_TABLES_LAW(film) ((film) == 18u)' in header
    rows = (tmp_path / 'out/film_tables.generated.c').read_text()
    assert '{14u, 0, 1u, 0, 0u, 17u, 0, 0, 0, 0, 0u},' in rows and '{20u, ' not in rows
    generate.write(tmp_path / 'none', ['film-sims'], 'x30-103')
    none = (tmp_path / 'none/film_tables.generated.h').read_text()
    assert '#define FILM_TABLES_SRGB(film) (0)' in none and '#define FILM_TABLES_LAW(film) (0)' in none
    listed = json.loads(generate.TABLES.read_text())
    other = tmp_path / 'tables.json'
    monkeypatch.setattr(generate, 'TABLES', other)
    other.write_text(json.dumps(dict(listed, built_in_law={'xe2s-111': [20]})))
    with pytest.raises(ValueError, match='built_in_law'):
        generate.law_films(['film-sims'], 'xe2s-111')
