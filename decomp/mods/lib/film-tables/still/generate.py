"""Per-film 17^3 delta-node tables over the RGB cube for lib/film-tables, as read-only C data (../README.md).

tables.json maps each firmware id to its films: a film's identity ID (lib/films/names.c: 14 ETERNA, 15 Classic
Negative) to where its table comes from, `x100vi-131` for one computed here from that update file
(firmware_tables.py, or xt20_tables.py for the X-T20) or a delta-node file over the RGB cube (lib/lut3d's LUT3D_RGB_NODE words at RGB_KNOTS,
zstd-compressed when it ends in .zst). A build takes only its own body's tables. Each file has a provenance sidecar
(NAME.table.json: its SHA-256); a file whose bytes differ from its sidecar refuses. A table's `order` (firmware_tables.table's, or the sidecar's) says where it sits against COLOR's
chroma level: `table-then-color` (the table stands in for X100VI stages before its
2x2, so the stage develops at COLOR 0 and the pass scales the table's output) or `color-then-table` (an X100VI 3D
table after the 2x2: COLOR stays in the stage and the nodes apply as they are) or `per-color-level` (one table per
COLOR chroma level in the sidecar's `levels`, each holding COLOR itself: the stage develops at COLOR 0 and the pass
takes the still's level's table as it is) or `curves-then-table` (the film's three channel curves, (3, 257) u14 as
'<u2' padded to whole words, then the words of its one later table over the RGB cube, if it has one: the stage
develops at COLOR 0 and join computes the still's table at COLOR's level, lib/film-derive). Every table lies over
the RGB cube (the sidecar's `layout` `rgb`, read by lut3d_rgb_delta; a table-then-color one is scaled to COLOR's level
at join by lut3d_rgb_with_color) at the sidecar's `grid` of 17 nodes per axis, RGB_KNOTS, the positions of the
X100VI's own 17^3 tables. tables.json's `srgb_in_table` lists, per firmware id, the films whose
table also carries the conversion to sRGB at COLOR SPACE sRGB (a film with no file gets a conversion-only table), and
`built_in_law` those whose built-in color-chrome law is composed ahead of it, and `toe_in_table` the films whose
composed table starts with the still's toe lookup away from the default settings (../README.md). With the film-tables-test mod
selected, ETERNA takes test_shift() and ETERNA BLEACH the identity instead, for its walkthroughs.

    python generate.py --out DIR --selection SELECTION_JSON --target TARGET_JSON --inputs RECEIPT_JSON
"""
import argparse
from compression import zstd
import hashlib
import json
import math
from pathlib import Path

import lz4.block
import numpy as np

from decomp.mods.lib.film_tables.still import firmware_tables, xt20_tables
from decomp.mods.lib.film_tables.still.firmware_tables import CURVE_SAMPLES, GRID, RGB_KNOTS, rgb_words
from decomp.mods.lib.film_tables.still.xt20_tables import INVERSE_SAMPLES
from tools import checked_inputs, firmware_registry
from tools.workspace import lfs

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[4]

TABLES = HERE / 'tables.json'
TEST_MOD = 'film-tables-test'
ETERNA, ETERNA_BLEACH = 14, 16


def identity():
    return rgb_words(np.zeros((GRID ** 3, 3)))


def test_shift():
    """A few levels: shadows lifted, chroma rotated with luma, at each node's full-range BT.601 color."""
    k = np.array(RGB_KNOTS, float)
    b, g, r = (a.ravel() for a in np.meshgrid(k, k, k, indexing='ij'))       # red fastest
    y = 0.299 * r + 0.587 * g + 0.114 * b
    cb, cr = (b - y) / 1.772, (r - y) / 1.402
    return rgb_words(np.stack([(255 - y) * 4 / 255, cr * y / 4096, -cb * y / 4096], -1))


# A packed table (pack, unpacked by packed.c): each node's Cb, Y and Cr field as its change from the node one B step
# before, as 16-bit planes in Cb, Y, Cr order split into their low bytes then their high bytes, compressed with lz4 HC.
B_STEP = GRID * GRID
FIELDS = ((0, 2047), (11, 1023), (21, 2047))


def pack(words):
    w = np.asarray(words, np.int64)
    before = np.concatenate([np.zeros(B_STEP, np.int64), w[:-B_STEP]])
    planes = np.concatenate([((w >> s & m) - (before >> s & m)) & 0xffff for s, m in FIELDS]).astype('<u2')
    return lz4.block.compress(planes.view(np.uint8).reshape(-1, 2).T.tobytes(), mode='high_compression',
                              compression=12, store_size=False)


def listed_tables(body):
    """{film ID: file or firmware id} of this firmware id's tables in tables.json."""
    return {int(film): source for film, source in json.loads(TABLES.read_text())['bodies'].get(body, {}).items()}


def sources(body):
    """{film ID: path} of this firmware id's table files."""
    return {film: ROOT / source for film, source in listed_tables(body).items() if source != firmware_tables.SOURCE}


def computed(body):
    """The film IDs of this firmware id whose tables firmware_tables computes."""
    return [film for film, source in listed_tables(body).items() if source == firmware_tables.SOURCE]


def update_files(body):
    """The files the computed tables of `body` are read from: the X100VI's update, and the updates of the body and of
    its factory tuning for its tone calibration, or the X-T20's
    recipes and color-chrome law."""
    if not computed(body):
        return []
    if body == xt20_tables.BODY:
        return [firmware_registry.source_path(firmware_registry.load(firmware_tables.SOURCE)), *xt20_tables.DATA]
    from decomp.mods.lib.films.generate import cfg_body
    return [firmware_registry.source_path(firmware_registry.load(firmware_id))
            for firmware_id in dict.fromkeys((firmware_tables.SOURCE, body, cfg_body(body)))]


def sidecar(path):
    return Path(str(path).removesuffix('.table.bin.zst').removesuffix('.table.bin') + '.table.json')


ORDERS = ('table-then-color', 'color-then-table', 'per-color-level', 'curves-then-table')
# struct film_derive_bank's fields, in order (a curves-then-table sidecar's `bank`).
BANK_FIELDS = ('axis', 'below', 'above', 'strength', 'luma_knots', 'chroma_knots', 'luma_offsets', 'luma_gains',
               'chroma_offsets', 'chroma_gains')
PROFILE_FIELDS = dict(matrix=9, chroma=4, corrections=5, gains=5, bounds=4)


def profile_pair(values):
    """Validate scalars used to invert the source and render both stages."""
    for role in ('source', 'target'):
        p = values[role]
        for field, count in PROFILE_FIELDS.items():
            if len(p[field]) != count or not all(math.isfinite(x) and abs(x) <= 65536 for x in p[field]):
                raise ValueError(f'invalid {role} profile {field}')
        if sorted(p['bounds']) != p['bounds'] or not all(type(v) is int and 0 <= v <= 255 for v in p['bounds']):
            raise ValueError(f'invalid {role} profile bounds')
        if not all(g + min(0, c) > 0 for g, c in zip(p['gains'], p['corrections'])):
            raise ValueError(f'invalid {role} profile gains')
    for field, count in (('inverse_matrix', 9), ('inverse_chroma', 4)):
        if len(values[field]) != count or not all(math.isfinite(x) and abs(x) <= 65536 for x in values[field]):
            raise ValueError(f'invalid {field}')
    return values


def profile_fixture():
    curve = np.rint(np.linspace(0, 16383, CURVE_SAMPLES)).astype('<u2')
    inverse = np.rint(np.linspace(0, 16383, INVERSE_SAMPLES)).astype('<u2')
    matrix = [1, 0, 0, 0, 1, 0, 0, 0, 1]
    chroma = [1, 0, 0, 1]
    profile = dict(matrix=matrix, chroma=chroma, corrections=[0] * 5, gains=[256] * 5,
                   bounds=[32, 96, 160, 224])
    pair = dict(source=profile, target=profile, inverse_matrix=matrix, inverse_chroma=chroma)
    return np.tile(curve, (3, 1)), None, (pair, np.tile(curve, (3, 1)), np.tile(inverse, (3, 1)))


def read_curves(raw, count):
    length = 3 * count * 2 + 2
    if len(raw) < length:
        raise ValueError('a curves-then-table file is missing three curves')
    curves = np.frombuffer(raw[:length - 2], '<u2').reshape(3, count)
    if curves.max() > 16383:
        raise ValueError('a channel curve leaves u14')
    return curves, raw[length:]


def tables(selection, body):
    """{film ID: (node words, order, COLOR levels, rgb, curves)} for this build of firmware id `body`: one table's
    words, or one per level in the levels' order for a per-color-level table (no levels otherwise); rgb is the grid
    of the table over the RGB cube (GRID); curves is a curves-then-table film's
    ((3, 257) channel curves, its bank's fields or None) (its words are its 3D table's, or none), else None."""
    if TEST_MOD in selection:
        if body == 'xt20-211':
            return {ETERNA: (np.concatenate([test_shift(), identity()]), ORDERS[2], (128, 154), GRID, None),
                    ETERNA_BLEACH: (identity(), ORDERS[3], (), GRID, profile_fixture())}
        return {ETERNA: (test_shift(), ORDERS[0], (), GRID, None),
                ETERNA_BLEACH: (identity(), ORDERS[0], (), GRID, None)}
    found = {}
    if films := computed(body):
        from tools.extract_x100vi_film_engine import x100vi_source
        image, _, _ = x100vi_source()
        for film in films:
            if body == xt20_tables.BODY:
                words, order, levels, curves = xt20_tables.table(image, film)
            else:
                (words, order, curves), levels = firmware_tables.table(image, body, film), ()
            found[film] = words, order, levels, GRID, curves
    for film, path in sources(body).items():
        if path.is_relative_to(ROOT) and lfs.unfetched(path):
            path = checked_inputs.request_lfs(path.relative_to(ROOT).as_posix(), root=ROOT)
        data = path.read_bytes()
        provenance = json.loads(sidecar(path).read_text())
        if (provenance['id'], provenance['sha256']) != (film, hashlib.sha256(data).hexdigest()):
            raise ValueError(f'{path}: bytes or film differ from {sidecar(path).name}')
        raw = zstd.decompress(data) if path.suffix == '.zst' else data
        if 'raw_sha256' in provenance and provenance['raw_sha256'] != hashlib.sha256(raw).hexdigest():
            raise ValueError(f'{path}: decoded bytes differ from {sidecar(path).name}')
        if provenance.get('order') not in ORDERS:
            raise ValueError(f'{sidecar(path).name}: order must be one of {ORDERS}')
        curves = None
        if provenance['order'] == ORDERS[3]:
            donor, raw = read_curves(raw, CURVE_SAMPLES)
            curves = (donor, provenance.get('bank'))
            if 'profile_pair' in provenance:
                if body != 'xt20-211' or curves[1]:
                    raise ValueError('profile-pair tables require a native-COLOR X-T20 stage and one folded post table')
                source, raw = read_curves(raw, CURVE_SAMPLES)
                inverse, raw = read_curves(raw, INVERSE_SAMPLES)
                curves += ((profile_pair(provenance['profile_pair']), source, inverse),)
        words = np.frombuffer(raw, '<u4')
        levels = tuple(provenance.get('levels', ())) if provenance['order'] == ORDERS[2] else ()
        if provenance['order'] == ORDERS[2] and (not levels or any(not 0 < v < 256 for v in levels)):
            raise ValueError(f'{sidecar(path).name}: a per-color-level table needs its levels')
        if (provenance.get('layout'), provenance.get('grid')) != ('rgb', GRID):
            raise ValueError(f'{sidecar(path).name}: a table lies over the RGB cube at {GRID} nodes per axis')
        curves_only = curves is not None and len(curves) == 2 and not words.size
        if words.shape != (GRID ** 3 * max(1, len(levels)),) and not curves_only:
            raise ValueError(f'{path}: {words.size} words, not {GRID ** 3 * max(1, len(levels))}')
        found[film] = words, provenance['order'], levels, GRID, curves
    return found


SRGB_ORDERS = ORDERS[1], ORDERS[3]


def listed(key, selection, body):
    """tables.json's film IDs under `key` for this build's body; none with the test mod."""
    return [] if TEST_MOD in selection else sorted(json.loads(TABLES.read_text()).get(key, {}).get(body, ()))


def srgb_films(selection, body):
    """Film IDs of this build whose table carries the conversion to sRGB (tables.json `srgb_in_table`): tables
    the pass computes into memory (curves-then-table) or can copy there as they are (color-then-table), and films
    with no table file, whose table is the conversion alone."""
    found = tables(selection, body)
    films = listed('srgb_in_table', selection, body)
    for film in films:
        if film in found and found[film][1] not in SRGB_ORDERS:
            raise ValueError(f'tables.json: srgb_in_table film {film} needs a table of order {SRGB_ORDERS}')
    return films


def toe_films(selection, body):
    """Film IDs of this build whose composed table starts with the still's toe lookup (tables.json `toe_in_table`):
    as srgb_films, a film with no table file gets a row with no nodes."""
    found = tables(selection, body)
    films = listed('toe_in_table', selection, body)
    for film in films:
        if film in found and found[film][1] not in SRGB_ORDERS:
            raise ValueError(f'tables.json: toe_in_table film {film} needs a table of order {SRGB_ORDERS}')
    return films


def law_films(selection, body):
    """Film IDs of this build whose composed table also takes the film's built-in color-chrome law (tables.json
    `built_in_law`), which runs between the table and the conversion."""
    films = listed('built_in_law', selection, body)
    if set(films) - set(srgb_films(selection, body)):
        raise ValueError('tables.json: built_in_law films must be srgb_in_table films')
    return films


def inputs(body):
    """Repository-relative input files of a build for `body`, with their SHA-256 (the target receipt)."""
    files = [TABLES, *(f for p in sources(body).values() for f in (p, sidecar(p))), *update_files(body)]
    return {str(f.relative_to(ROOT)): hashlib.sha256(f.read_bytes()).hexdigest() for f in files}


def write(out, selection, body):
    found = tables(selection, body)
    # A film listed for the conversion or the toe with no table file: no nodes, its composed table starts from no
    # change.
    for film in sorted({*srgb_films(selection, body), *toe_films(selection, body)}):
        found.setdefault(film, (np.zeros(0, np.uint32), ORDERS[1], (), GRID, None))
    found = sorted(found.items())
    # The XPP still pass reads its native-color post tables directly.
    packed = {
        film: pack(words) for film, (words, order, _, _, _) in found
        if body != 'xt20-211' and len(words) and order in SRGB_ORDERS
    }
    profiles = {
        film: curves[2] for film, (_, _, _, _, curves) in found
        if curves is not None and len(curves) == 3
    }
    macro = lambda films: " || ".join(f"(film) == {f}u" for f in films) or "0"
    out.mkdir(parents=True, exist_ok=True)
    (out / 'film_tables.generated.h').write_text(
        '/* Generated by lib/film-tables/still/generate.py. */\n'
        '#ifndef FILM_TABLES_GENERATED_H\n#define FILM_TABLES_GENERATED_H\n'
        f'#define FILM_TABLES_COUNT {len(found)}\n'
        f'#define FILM_TABLES_HAS_PROFILE_PAIR {int(bool(profiles))}\n'
        '/* 1 with a table-then-color table, the only kind a still scales to COLOR into a buffer of its own. */\n'
        f'#define FILM_TABLES_HAS_TABLE_THEN_COLOR {int(any(len(t[0]) and t[1] == ORDERS[0] for _, t in found))}\n'
        f'#define FILM_TABLES_CURVE_SAMPLES {CURVE_SAMPLES}\n'
        '/* 1 for a film whose table carries the conversion to sRGB at COLOR SPACE sRGB. */\n'
        f'#define FILM_TABLES_SRGB(film) ({macro(srgb_films(selection, body))})\n'
        '/* 1 for a film whose composed table takes its built-in color-chrome law ahead of the conversion. */\n'
        f'#define FILM_TABLES_LAW(film) ({macro(law_films(selection, body))})\n'
        '/* order: 0 table-then-color, 1 color-then-table, 2 per-color-level (level_count tables in levels\' order),\n'
        ' * 3 curves-then-table (curves: the film\'s three channel curves; bank: its color bank, a\n'
        ' * struct film_derive_bank, or 0; nodes: its 3D table, or 0).\n'
        ' * rgb: the grid of nodes over the RGB cube (lut3d_rgb_delta). Packed tables\n'
        ' * store their 3D data in packed (packed.h: packed_size bytes). */\n'
        'struct film_table { unsigned int film; const unsigned int *nodes; unsigned int order;\n'
        '                    const unsigned char *levels; unsigned int level_count; unsigned int rgb;\n'
        '                    const unsigned short (*curves)[FILM_TABLES_CURVE_SAMPLES]; const void *bank;\n'
        '                    const struct film_derive_profile_pair *profile_pair;\n'
        '                    const unsigned char *packed; unsigned int packed_size; };\n'
        'extern const struct film_table film_tables[];\n#endif\n')
    lines = ['/* Generated by lib/film-tables/still/generate.py. */', '#include "film_tables.generated.h"',
             '#include "film_derive.h"']
    def c_array(values, encode=str):
        return '{' + ', '.join(map(encode, values)) + '}'

    def c_float(value):
        return f'{float(value)!r}f'

    def emit_curves(name, values, count):
        lines.append(f'static const unsigned short {name}[3][{count}] = {{')
        lines.extend(f'    {c_array(row, lambda value: str(int(value)))},' for row in values)
        lines.append('};')

    def c_profile(profile, name):
        fields = [f'.{k} = {c_array(profile[k], str if k == "bounds" else c_float)}' for k in PROFILE_FIELDS]
        return '{' + ', '.join([*fields, f'.curves = {name}']) + '}'

    if not found:
        lines.append('typedef int film_tables_none;')
    for film, (words, _, levels, _, curves) in found:
        if levels:
            lines.append(f'static const unsigned char levels_{film:03d}[{len(levels)}] = {{{", ".join(map(str, levels))}}};')
        if curves is not None:
            emit_curves(f'curves_{film:03d}', curves[0], CURVE_SAMPLES)
            if curves[1]:
                lines.append(f'static const struct film_derive_bank bank_{film:03d} = {{'
                             + ', '.join(str(int(curves[1][k])) if isinstance(curves[1][k], int) else
                                         '{' + ', '.join(str(int(v)) for v in curves[1][k]) + '}' for k in BANK_FIELDS)
                             + '};')
        if film in profiles:
            pair, source, inverse = profiles[film]
            source_name, inverse_name = f'source_curves_{film:03d}', f'inverse_curves_{film:03d}'
            emit_curves(source_name, source, CURVE_SAMPLES)
            emit_curves(inverse_name, inverse, INVERSE_SAMPLES)
            lines += [
                f'static const struct film_derive_profile_pair profile_{film:03d} = {{',
                f'    .source = {c_profile(pair["source"], source_name)},',
                f'    .target = {c_profile(pair["target"], f"curves_{film:03d}")},',
                f'    .inverse_matrix = {c_array(pair["inverse_matrix"], c_float)},',
                f'    .inverse_chroma = {c_array(pair["inverse_chroma"], c_float)},',
                f'    .inverse_curves = {inverse_name},',
                '};',
            ]
        if film in packed:
            lines.append(f'static const unsigned char packed_{film:03d}[{len(packed[film])}] = {{')
            lines += ['    ' + ', '.join(map(str, packed[film][i:i + 24])) + ',' for i in range(0, len(packed[film]), 24)]
            lines.append('};')
        elif len(words):
            lines.append(f'static const unsigned int film_{film:03d}[{len(words)}] = {{')
            lines += ['    ' + ', '.join(f'0x{w:08x}u' for w in words[i:i + 6]) + ',' for i in range(0, len(words), 6)]
            lines.append('};')
    if found:
        lines.append('const struct film_table film_tables[FILM_TABLES_COUNT] = {')
        lines += [f'    {{{film}u, ' + (f'film_{film:03d}' if len(words) and film not in packed else '0') + f', {ORDERS.index(order)}u, '
                  + (f'levels_{film:03d}, {len(levels)}u' if levels else '0, 0u') + f', {rgb}u, '
                  + (f'curves_{film:03d}, ' + (f'&bank_{film:03d}' if curves[1] else '0') if curves is not None else '0, 0')
                  + (f', &profile_{film:03d}' if film in profiles else ', 0')
                  + (f', packed_{film:03d}, {len(packed[film])}u' if film in packed else ', 0, 0u') + '},'
                  for film, (words, order, levels, rgb, curves) in found]
        lines.append('};')
    (out / 'film_tables.generated.c').write_text('\n'.join(lines) + '\n')


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    p.add_argument('--out', type=Path, required=True)
    p.add_argument('--selection', type=Path, required=True)
    p.add_argument('--target', type=Path, required=True)
    p.add_argument('--inputs', type=Path, required=True)
    a = p.parse_args(argv)
    body = json.loads(a.target.read_text())['firmware']
    write(a.out, json.loads(a.selection.read_text()), body)
    a.inputs.write_text(json.dumps(inputs(body), sort_keys=True, indent=2) + '\n')


if __name__ == '__main__':
    main()
