"""The pass of FILM BORDERS and NEGATIVE (pass.c), host-compiled, on synthetic pictures: which bytes it
changes, the labels and the roll it hands lib/film-border, NEGATIVE's rows against lib/film-negative's
model, and what it refuses. Not ARM execution, caches or the still-pass providers."""
import ctypes as ct
from pathlib import Path

import numpy as np
import pytest

from decomp.mods.lib.film_border.tests import film_border_host as host
from decomp.mods.lib.film_negative import model
from tools.ctest.ninja import HostBuilder, HostLink, HostObject

MODS = Path(__file__).resolve().parents[2]
LIB = MODS / 'lib'
FILM = 'PROVIA'
SIZE = (1024, 768)
BAND = 32
APPLY, SKIP, REFUSED = 0, 2, -1
DRAWN, TOO_SMALL, NOT_ASKED = 0, 2, 1
CLEAR_HOLE = 0x817efafa                   # fm_film_border.h: near white (252, 250, 246)
BLACK = 0x80800000


class Look(ct.Structure):
    _fields_ = [('style', ct.c_int), ('frame', ct.c_uint), ('negative', ct.c_bool), ('advance', ct.c_bool),
                ('film', ct.c_char_p), ('recipe', ct.c_char_p)]


@pytest.fixture(scope='module')
def pass_library():
    flags = ('-fPIC', '-O2', '-fno-strict-aliasing', '-Wall', '-Wextra', '-Werror', '-DFM_FEATURE_KEY=90')
    includes = tuple(LIB / part / 'include' for part in
                     ('film-border', 'film-border/print', 'film-negative', 'color', 'still-passes/exr2/negative-tables', 'still-passes/host', 'still-passes', 'event', 'features', 'lz4'))
    includes += (LIB / 'lz4', MODS / 'include')
    sources = [Path(__file__).with_name('pass_host.c'), LIB / 'film-negative/negative.c', LIB / 'film-negative/packed.c',
               LIB / 'still-passes/exr2/negative-tables/unpack.c',
               LIB / 'still-passes/exr2/negative-tables/packed.generated.c']
    sources += [LIB / 'film-border' / name for name in
                ('border.c', 'font.c', 'smooth.c', 'labels.c', 'print/edge_font.generated.c')]
    objects = tuple(HostObject(source, flags, includes, optional_warnings=False) for source in sources)
    objects += (HostObject(LIB / 'lz4/encoder.c', ('-fPIC', '-O2'), includes, optional_warnings=False),)
    library = ct.CDLL(str(HostBuilder(host.ROOT, cc='cc').build_library(HostLink('film_borders_pass', objects))))
    library.borders_shoot.argtypes = [ct.POINTER(Look), ct.c_void_p, ct.c_uint, ct.c_uint, ct.c_uint,
                                      ct.POINTER(ct.c_uint * 4), ct.c_uint]
    return library


@pytest.fixture(scope='module')
def reference():
    return host.build()


def picture(width, height):
    rng = np.random.default_rng(7)
    ramp = np.linspace(30, 220, width)[None, :, None] * np.ones((height, 1, 3))
    return host.pack(np.clip(ramp + rng.normal(0, 8, (height, width, 3)), 0, 255).astype(np.uint8))


def word(library, name):
    return ct.c_uint.in_dll(library, name).value


def shoot(library, packed, style, frame=12, negative=False, advance=True, recipe=None, window=None, padding=32,
          band=BAND):
    """(settle result, the picture, its row padding)."""
    height, pairs, _ = packed.shape
    stride = pairs * 4 + padding
    rows = np.full((height, stride), 0xa7, np.uint8)
    rows[:, :pairs * 4] = packed.reshape(height, pairs * 4)
    look = Look(style, frame, negative, advance, FILM.encode(), recipe)
    saved = (ct.c_uint * 4)(*(window or (0, 0, pairs * 2, height)))
    settled = library.borders_shoot(ct.byref(look), rows.ctypes.data, pairs * 2, height, stride, ct.byref(saved), band)
    return settled, rows[:, :pairs * 4].reshape(packed.shape), rows[:, pairs * 4:]


def labels(style, frame, film=FILM):
    if style == host.CONVERSION:
        return f'{frame}  {host.ARROW}  {frame}A', f'{film}  {frame}A {host.ARROW}', frame
    return f'{host.ARROW} {frame}', f'{film} {host.ARROW} {frame}A', 0


@pytest.mark.parametrize('style', range(5), ids=host.STYLE_NAMES)
def test_every_style_is_the_libraries_frame(pass_library, reference, style):
    source = picture(*SIZE)
    ct.c_int.in_dll(pass_library, 'borders_frame').value = 12
    settled, got, padding = shoot(pass_library, source, style)
    top, bottom, bars = labels(style, 12)
    want, _, _, status = host.draw(reference, source, style, top, bottom, barcode=bars)
    assert (settled, status, word(pass_library, 'borders_last_status')) == (APPLY, 0, DRAWN)
    np.testing.assert_array_equal(got, want)
    assert np.all(padding == 0xa7), 'the row padding is untouched'
    assert word(pass_library, 'borders_frame') == 13, 'the roll moves on'
    assert (word(pass_library, 'borders_last_style'), word(pass_library, 'borders_last_width')) == (style, SIZE[0])


def test_the_roll_wraps_after_36_frames(pass_library):
    source = picture(640, 480)
    ct.c_int.in_dll(pass_library, 'borders_frame').value = 0
    for frame, printed, following in ((0, 1, 2), (35, 35, 36), (36, 36, 1), (37, 1, 2)):
        shoot(pass_library, source, host.THIN, frame=frame)
        assert (word(pass_library, 'borders_last_frame'), word(pass_library, 'borders_frame')) == (printed, following)
    shoot(pass_library, source, host.THIN, frame=9, advance=False)
    assert word(pass_library, 'borders_frame') == 2, 'a conversion does not move the roll'


@pytest.mark.parametrize('window', ((160, 107, 960, 640), (282, 188, 716, 476)))
@pytest.mark.parametrize('style', (host.CONVERSION, host.NEGATIVE))
def test_the_frame_is_laid_out_in_the_saved_window(pass_library, reference, window, style):
    """35 and 50 mm save a centered window of the picture and scale it: the frame is drawn on that window
    as on a whole picture of its size, and the rest is untouched."""
    source = picture(1280, 852)
    settled, got, _ = shoot(pass_library, source, style, frame=5, window=window)
    x, y, width, height = window
    inside = (slice(y, y + height), slice(x // 2, (x + width) // 2))
    top, bottom, bars = labels(style, 5)
    want, _, _, _ = host.draw(reference, source[inside], style, top, bottom, barcode=bars)
    assert settled == APPLY
    assert (word(pass_library, 'borders_last_window_x'), word(pass_library, 'borders_last_window_y')) == (x, y)
    np.testing.assert_array_equal(got[inside], want)
    outside = np.ones(source.shape[:2], bool)
    outside[inside] = False
    np.testing.assert_array_equal(got[outside], source[outside])


def test_a_recipe_follows_the_film(pass_library):
    shoot(pass_library, picture(*SIZE), host.NEGATIVE, recipe=b'SUMMER STREET')
    bottom = (ct.c_char * 96).in_dll(pass_library, 'borders_last_bottom').value.decode('latin-1')
    assert bottom == f'PROVIA {host.ARROW} 12A  SUMMER STREET {host.ARROW} 12A'


def test_a_picture_too_small_to_frame_is_left_alone(pass_library):
    source = picture(96, 64)
    settled, got, _ = shoot(pass_library, source, host.NEGATIVE)
    assert (settled, word(pass_library, 'borders_last_status')) == (SKIP, TOO_SMALL)
    np.testing.assert_array_equal(got, source)


@pytest.mark.parametrize('band', (1, 32, 340))
def test_negative_without_a_frame(pass_library, band):
    source = picture(512, 340)
    shots = word(pass_library, 'borders_shots')
    settled, got, padding = shoot(pass_library, source, -1, negative=True, band=band)
    assert (settled, word(pass_library, 'negative_last_status')) == (APPLY, 0)
    assert word(pass_library, 'borders_shots') == shots, 'BORDERS OFF draws no frame'
    np.testing.assert_array_equal(got, model.negate_packed(source))
    assert np.all(padding == 0xa7)


def test_a_frame_alone_leaves_negative_unasked(pass_library):
    shoot(pass_library, picture(*SIZE), host.THIN)
    assert word(pass_library, 'negative_last_status') == NOT_ASKED


@pytest.mark.parametrize('style', (host.NEGATIVE, host.SLIDE, host.INSTANT, host.THIN))
def test_the_frame_on_a_negative(pass_library, reference, style):
    source = picture(*SIZE)
    settled, got, _ = shoot(pass_library, source, style, frame=4, negative=True)
    height, pairs, _ = source.shape
    status, lay = host.layout(reference, style, pairs * 2, height)
    assert (settled, status) == (APPLY, 0)
    lay.ground = model.negate_word(BLACK if style == host.NEGATIVE else lay.ground)
    lay.hole_color = CLEAR_HOLE           # empty film: the scanner's light, in every style
    lay.ink = model.negate_word(lay.ink)
    want = model.negate_packed(source).reshape(height, pairs * 4).copy()
    raster = host.Raster(reference, want.ctypes.data, pairs * 2, height, pairs * 4)
    top, bottom, _ = labels(style, 4)
    assert reference.FM_Border_draw(ct.byref(raster), ct.byref(lay), top.encode('latin-1'),
                                     bottom.encode('latin-1')) == 0
    np.testing.assert_array_equal(got, want.reshape(source.shape))
    if style == host.NEGATIVE:
        r, g, b = model.word_rgb(lay.ground)
        assert r > g > b, 'the rebate is the orange film base'
        # The perforations are brighter than the film base in every channel, so they invert to black.
        assert all(h > base + 10 for h, base in zip(model.word_rgb(CLEAR_HOLE), (r, g, b)))
