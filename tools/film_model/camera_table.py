"""A ported film's table as the camera runs it (lib/film-tables): the node words of a table over the RGB cube ->
lib/lut3d's integer delta kernel (lut3d_rgb_delta).

The kernel model is lib/lut3d's test_lut3d_delta.delta_reference, which its tests hold bit-exact to the C kernel
(one lookup per 8 words at their mean, 4- and 1-word fallbacks over the SAD limits, the row's rounding level:
`row_rounds`, as film_tables.c passes lut3d_delta_round). The color-chrome law is lib/color-chrome's integer model
(law.py config/tables/apply), which its tests hold bit-exact to the C pass.

REALA ACE's COLOR CHROME bank applies its built-in law at COLOR CHROME OFF / FX BLUE OFF. The law is the X100VI's
selective-color group with its firmware rows, so REALA's hardware stage alone includes it (built_in,
built_in_plane), and its composed table takes it (with_law).
"""
import functools
import json
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]


# film_tables' settings names of the films whose bank folds a law at OFF/OFF.
BUILT_IN = {'REALA_ACE': 'REALA ACE'}
SPAN, SAD8, SAD4 = 8, 128, 128      # words per lookup; lib/film-tables film_tables.c SAD8 / SAD4 (camera_table_test)


@functools.lru_cache(maxsize=None)
def _law(film, working=False):
    from decomp.mods.lib.color_chrome import law
    return law.tables(law.config(law.load(), 0, 0, reala=True, film=BUILT_IN[film], working=working))


def fold(nodes, film, working=False):
    """Absolute (Y, Cb, Cr) bytes through the film's OFF/OFF law, each as a pair of equal lumas (Y0 = Y1).
    `working`: the nodes are X100VI working codes, which take the law's working-code bank."""
    nodes = np.asarray(nodes, np.uint8)
    if film not in BUILT_IN:
        return nodes.copy()
    from decomp.mods.lib.color_chrome import law
    packed = np.c_[nodes[:, 0], nodes[:, 0], nodes[:, 1], nodes[:, 2]].astype(np.uint8)[None]
    out = nodes.copy()
    out[:, 0] = law.apply(packed, *_law(film, working))[0, :, 0]
    return out


def built_in(ycc, film):
    """Float YCbCr samples (n, 3) through the film's built-in law, as the hardware stage alone runs it (the
    X100VI's selective-color group; on the camera, lib/color-chrome's pass at OFF/OFF): the integer law's luma
    drop at the rounded bytes, on working codes. Chroma and every other film are unchanged."""
    out = np.array(ycc, float)
    if film in BUILT_IN:
        q = np.clip(np.rint(out), 0, 255).astype(np.uint8)
        out[:, 0] -= q[:, 0].astype(float) - fold(q, film, working=True)[:, 0]
    return out


def built_in_plane(plane, film):
    """A packed (rows, pairs, 4) working-code plane through the film's built-in law, as the color-chrome pass runs
    it on a still developed in working codes."""
    if film not in BUILT_IN:
        return plane
    from decomp.mods.lib.color_chrome import law
    return np.concatenate([law.apply(plane[r:r + 64], *_law(film, True)) for r in range(0, len(plane), 64)])


def row_rounds(rows, spans):
    """The kernel's rounding level of every span of `rows` plane rows of `spans` spans each, from row 0."""
    from decomp.mods.lib.lut3d.tests import test_lut3d_delta as td
    return np.repeat(td.delta_round(np.arange(rows)), spans)


# An rgb table's grid -> its node positions on R, G and B (lib/film-tables' RGB_KNOTS): 9 evenly spaced, or the 17
# of the X100VI's own 3D tables.
RGB_KNOTS = {9: None, 17: (*range(0, 256, 16), 255)}


def _rgb_grid(words):
    return next(n for n in RGB_KNOTS if n ** 3 == np.size(words))


def rgb_kernel(words, packed, round=128):
    """lib/lut3d's delta kernel (lut3d_rgb_delta) on (n, 4) Y0 Y1 Cb Cr words (n a multiple of SPAN), for a table
    over the RGB cube of 9^3 or 17^3 words; round: the rounding level, one or one per span (row_rounds)."""
    from decomp.mods.lib.lut3d.tests import test_lut3d_delta as td
    n = _rgb_grid(words)
    axes = td.rgb_axes(n, RGB_KNOTS[n] and [list(RGB_KNOTS[n])] * 3)
    return td.delta_reference(axes, np.asarray(words, np.uint32), np.asarray(packed, np.uint8), SPAN, SAD8, SAD4,
                              round=round)[0]


def table(plane, words, kernel=rgb_kernel):
    """A shipped table's words on a plane (rows of whole spans), through the kernel with each row's
    rounding level."""
    flat = plane.reshape(-1, 4)
    n = len(flat) // SPAN * SPAN
    step = SPAN << 16
    rounds = row_rounds(plane.shape[0], plane.shape[1] // SPAN)
    out = [kernel(words, flat[i:min(i + step, n)], rounds[i // SPAN:min(i + step, n) // SPAN])
           for i in range(0, n, step)]
    return np.concatenate([*out, flat[n:]]).astype(np.uint8).reshape(plane.shape)


def rgb_words(change, grid=9):
    """The node words of a grid^3 table over the RGB cube from change(ycc) -> ycc: at the kernel's node positions,
    red fastest, the change of each node's own color with its fraction bits (lib/lut3d's LUT3D_RGB_NODE: luma to a
    quarter code, chroma to an eighth)."""
    pos = RGB_KNOTS[grid] or (np.arange(grid) * 255 + (grid - 1) // 2) // (grid - 1)
    b, g, r = np.meshgrid(pos, pos, pos, indexing='ij')
    rgb = np.stack([r.ravel(), g.ravel(), b.ravel()], -1).astype(float)
    ycc = np.c_[rgb @ [0.299, 0.587, 0.114], 128 + rgb @ [-0.168736, -0.331264, 0.5], 128 + rgb @ [0.5, -0.418688, -0.081312]]
    from decomp.mods.lib.lut3d.tests import test_lut3d_delta as td
    return td.rgb_nodes(change(ycc) - ycc)


DERIVE_SAMPLES = 257     # lib/film-derive's FILM_DERIVE_SAMPLES
STAGE_KEYS = ('chroma', 'bounds', 'corrections', 'gains', 'segments', 'points')


@functools.lru_cache(maxsize=None)
def _derive():
    import ctypes
    from tools.ctest.ninja import HostBuilder, HostLink, HostObject
    lib = ROOT / 'decomp/mods/lib/film-derive'
    obj = HostObject(lib / 'film_derive.c', ('-fPIC', '-O2'), (lib / 'include',), optional_warnings=False)
    return ctypes.CDLL(str(HostBuilder(ROOT, cc='cc').build_library(HostLink('film_derive', (obj,)))))


BANK_FIELDS = (('axis', 1, 'H'), ('below', 1, 'H'), ('above', 1, 'H'), ('strength', 1, 'h'), ('luma_knots', 3, 'B'),
               ('chroma_knots', 2, 'B'), ('luma_offsets', 4, 'h'), ('luma_gains', 4, 'H'), ('chroma_offsets', 3, 'h'),
               ('chroma_gains', 3, 'H'))


def derived_words(curves, after, stage, level=128, grid=17, bank=None):
    """The table lib/film-tables' join computes for a curves-then-table film (lib/film-derive, the camera's own C):
    grid^3 node words at COLOR's chroma `level` from the film's three channel curves ((3, 257) u14), its bank
    (firmware_tables.bank_fields; None: none), its 3D table's words (None: none) and the stage's recipe fields
    (STAGE_KEYS)."""
    import ctypes as c
    types = dict(chroma=c.c_short, bounds=c.c_ubyte, corrections=c.c_short, gains=c.c_ushort, segments=c.c_ubyte,
                 points=c.c_ushort)
    keep = [(types[k] * len(stage[k]))(*[int(v) for v in stage[k]]) for k in STAGE_KEYS]

    class Stage(c.Structure):
        _fields_ = [(k, c.POINTER(types[k])) for k in STAGE_KEYS]

    class Derive(c.Structure):
        _fields_ = [('stage', Stage), ('inverse', c.c_int * 4), ('lut', c.c_ushort * 1025 * 3)]
    samples = (c.c_ushort * DERIVE_SAMPLES * 3)(*[(c.c_ushort * DERIVE_SAMPLES)(*[int(v) for v in row])
                                                  for row in np.asarray(curves).reshape(3, DERIVE_SAMPLES)])
    d, out = Derive(), (c.c_uint * grid ** 3)()
    if _derive().film_derive_prepare(c.byref(d), c.byref(Stage(*keep)), samples):
        raise ValueError('the stage has no chroma: nothing to derive')
    knots = RGB_KNOTS[grid] or tuple((np.arange(grid) * 255 + (grid - 1) // 2) // (grid - 1))
    later = None if after is None else (c.c_uint * grid ** 3)(*[int(v) for v in after])
    kinds = dict(H=c.c_ushort, h=c.c_short, B=c.c_ubyte)

    class Bank(c.Structure):
        _fields_ = [(name, kinds[kind] if count == 1 else kinds[kind] * count) for name, count, kind in BANK_FIELDS]
    held = None if bank is None else Bank(*[int(bank[name]) if count == 1 else (kinds[kind] * count)(*bank[name])
                                            for name, count, kind in BANK_FIELDS])
    _derive().film_derive_nodes(c.byref(d), int(level), None if held is None else c.byref(held), later, grid,
                                (c.c_ubyte * (3 * grid))(*knots * 3), out)
    return np.frombuffer(out, np.uint32).copy()


def srgb_in_table(body, film_id):
    """Whether a still of the film on `body` at COLOR SPACE sRGB, effects off, takes its table with the conversion
    to sRGB composed and no color-space pass (lib/film-tables' tables.json `srgb_in_table`)."""
    listed = json.loads((ROOT / 'decomp/mods/lib/film-tables/still/tables.json').read_text()).get('srgb_in_table', {})
    return film_id in listed.get(body, ())


# Films whose still at COLOR SPACE sRGB develops with the sRGB recipe and no conversion (lib/films' generate.py
# STILL_SRGB_DIRECT).
SRGB_DIRECT = {'ACROS', 'ACROS_YE', 'ACROS_R', 'ACROS_G'}


def no_change(grid=17):
    """The grid^3 table over the RGB cube that changes nothing (a film with no table file)."""
    return np.full(grid ** 3, 1024 | 512 << 11 | 1024 << 21, np.uint32)


@functools.lru_cache(maxsize=None)
def _color_space():
    """lib/color-space's C, built for the host."""
    import ctypes as c
    from decomp.mods.lib.color_space.generate import host_include
    from tools.ctest.ninja import HostBuilder, HostLink, HostObject
    lib = ROOT / 'decomp/mods/lib/color-space'
    obj = HostObject(lib / 'color_space.c', ('-fPIC', '-O2'), (lib / 'include', host_include()), optional_warnings=False)
    return c.CDLL(str(HostBuilder(ROOT, cc='cc').build_library(HostLink('color_space', (obj,)))))


def color_space(direction, ycc):
    """lib/color-space's x70_color_space_color on YCbCr (n, 3), 8-bit scale: direction 0 to working codes (Adobe
    RGB), 1 to sRGB."""
    import ctypes as c
    out = []
    for y, cb, cr in np.asarray(ycc, float):
        color = (c.c_int * 3)(round(y * 256), round((cb - 128) * 256), round((cr - 128) * 256))
        _color_space().x70_color_space_color(direction, color)
        out.append((color[0] / 256, 128 + color[1] / 256, 128 + color[2] / 256))
    return np.array(out)


def with_law(words, film, grid=17):
    """A grid^3 table over the RGB cube with the film's OFF / OFF built-in law composed at each node and no
    conversion, as lib/film-tables builds a BUILT_IN film's table at COLOR SPACE Adobe RGB (film_tables.c with_law,
    REALA ACE's working-code bank); every other film's words unchanged."""
    words = np.asarray(words, np.uint32)
    if film not in BUILT_IN:
        return words.copy()
    import ctypes as c
    from decomp.mods.lib.color_chrome import law
    derive, tables = _derive(), _law(film, True)

    @c.CFUNCTYPE(None, c.c_void_p, c.POINTER(c.c_int))
    def law_only(_, color):
        q = np.clip([(color[0] + 128) >> 8, 128 + ((color[1] + 128) >> 8), 128 + ((color[2] + 128) >> 8)], 0, 255)
        packed = np.array([[[q[0], q[0], q[1], q[2]]]], np.uint8)
        color[0] -= int(q[0] - law.apply(packed, *tables)[0, 0, 0]) * 256
    knots = RGB_KNOTS[grid] or tuple((np.arange(grid) * 255 + (grid - 1) // 2) // (grid - 1))
    out = (c.c_uint * grid ** 3)(*[int(v) for v in words])
    derive.film_derive_then(out, grid, (c.c_ubyte * (3 * grid))(*knots * 3), law_only, None)
    return np.frombuffer(out, np.uint32).copy()


def with_srgb(words, grid=17, film=None, chrome=None):
    """A grid^3 table over the RGB cube with the conversion to sRGB composed at each node, by the camera's own C
    (lib/film-derive's film_derive_then over lib/color-space's x70_color_space_color), as lib/film-tables builds it.
    The color-chrome law takes each node's luma drop at its rounded bytes first (film_tables.c with_law): `chrome`
    (COLOR CHROME EFFECT, FX BLUE) levels of the working-code bank, REALA ACE's for a film with a built-in law
    (BUILT_IN); without `chrome`, that film's built-in OFF / OFF law."""
    import ctypes as c
    from decomp.mods.lib.color_chrome import law
    derive, space = _derive(), _color_space()
    tables = _law(film, True) if chrome is None and film in BUILT_IN else None if chrome is None else \
        (lambda config: config and law.tables(config))(
            law.config(law.load(), *chrome, reala=film in BUILT_IN, film=BUILT_IN.get(film), working=True))

    @c.CFUNCTYPE(None, c.c_void_p, c.POINTER(c.c_int))
    def to_srgb(_, color):
        if tables:
            q = np.clip([(color[0] + 128) >> 8, 128 + ((color[1] + 128) >> 8), 128 + ((color[2] + 128) >> 8)], 0, 255)
            packed = np.array([[[q[0], q[0], q[1], q[2]]]], np.uint8)
            color[0] -= int(q[0] - law.apply(packed, *tables)[0, 0, 0]) * 256
        space.x70_color_space_color(1, color)
    knots = RGB_KNOTS[grid] or tuple((np.arange(grid) * 255 + (grid - 1) // 2) // (grid - 1))
    out = (c.c_uint * grid ** 3)(*[int(v) for v in words])
    derive.film_derive_then(out, grid, (c.c_ubyte * (3 * grid))(*knots * 3), to_srgb, None)
    return np.frombuffer(out, np.uint32).copy()


def rgb_with_color(words, level, grid=17):
    """lib/lut3d's lut3d_rgb_with_color on a grid^3 table at its node positions: each node's output chroma about
    neutral times level / 128, its luma change kept (lib/film-tables' table-then-color over the RGB cube)."""
    from decomp.mods.lib.lut3d.tests import test_lut3d_delta as td
    return td.rgb_with_color(words, level, RGB_KNOTS[grid] or (np.arange(grid) * 255 + (grid - 1) // 2) // (grid - 1))


def lookup(words, ycc, kernel=rgb_kernel):
    """The camera's output for flat colors (YCbCr floats): each sample as SPAN equal words, as a uniform
    patch of it reaches the kernel."""
    q = np.rint(np.clip(np.asarray(ycc, float), 0, 255)).astype(np.uint8)
    packed = np.repeat(np.c_[q[:, 0], q[:, 0], q[:, 1], q[:, 2]], SPAN, 0)
    from decomp.mods.lib.lut3d.tests import test_lut3d_delta as td
    out = np.mean([kernel(words, packed, level)[::SPAN] for level in td.ROUND], 0)      # a patch's eight rows
    return np.c_[out[:, 0], out[:, 2], out[:, 3]]
