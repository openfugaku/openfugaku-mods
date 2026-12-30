"""Packed artwork expands to the paths it was packed from."""
import ctypes
from pathlib import Path
import struct

import pytest

from decomp.mods.lib.packed_artwork.pack import PackError, TOLERANCE, pack
from tools.ctest.ninja import HostBuilder, HostLink, HostObject
from tools.gvff import GVFF
from tools.gvff_from_svg import compile_svg

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
STEP = (0.01, 0.01)
SVG = ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 400 300">'
       '<path fill-rule="evenodd" d="M0 0L400 0L400 300L0 300ZM10.25 10.5L20 10.5L20 20.75Z"/>'
       # Four segments: an aligned count, which stock still pads.
       '<path d="M399.99 299.99L0.01 0.01L200 0.01Z"/>'
       '<path d="M100 100C100.01 100.02 150.5 90 160 100L160 100Z"/></svg>')


class Reader(ctypes.Structure):
    _fields_ = [('resource', ctypes.c_void_p), ('packed', ctypes.c_void_p),
                ('cursor', ctypes.c_void_p), ('remaining', ctypes.c_uint),
                ('x', ctypes.c_int), ('y', ctypes.c_int)]


@pytest.fixture(scope='session')
def library():
    source = HostObject(LIB / 'packed.c', ('-std=gnu99', '-O1', '-Wall', '-Wextra', '-Werror', '-fPIC'), (LIB / 'include',))
    lib = ctypes.CDLL(str(HostBuilder(ROOT).build_library(HostLink('packed-artwork', (source,)))))
    lib.FM_PackedArtwork_find.restype = ctypes.c_void_p
    return lib


def expand(library, blob, capacity=None):
    """The GVFF batches C expands `blob` to."""
    source = (ctypes.c_uint32 * (len(blob) // 4 + 1)).from_buffer_copy(blob + bytes(8))
    at = library.FM_PackedArtwork_find(source)
    assert at
    least = struct.unpack_from('<I', blob, at - ctypes.addressof(source) + 64)[0]
    capacity = capacity or least
    guard = b'\xa5' * 16
    buffer = ctypes.create_string_buffer(capacity + 16)
    buffer[capacity:] = guard
    reader = Reader()
    assert library.FM_PackedArtwork_open(ctypes.byref(reader), source)
    batches = []
    while count := library.FM_PackedArtwork_next(ctypes.byref(reader), buffer, capacity):
        batch = GVFF.parse(buffer.raw[:capacity])
        assert len(batch.paths) == count and buffer.raw[capacity:] == guard
        batches.append(batch)
    assert reader.remaining == 0
    return batches


def assert_same(vector, batches):
    paths = [path for batch in batches for path in batch.paths]
    assert len(paths) == len(vector.paths)
    for ours, theirs in zip(paths, vector.paths):
        assert ours.words == theirs.words and ours.segments == theirs.segments
        assert ours.padding == theirs.padding
        assert ours.coordinates == pytest.approx(theirs.coordinates, abs=TOLERANCE)
    for batch in batches:
        assert batch.bounds == vector.bounds
        assert [p.words for p in batch.paints] == [p.words for p in vector.paints]


@pytest.mark.parametrize('capacity', [None, 4096])
def test_expands_to_the_same_paths(library, capacity):
    vector = compile_svg(SVG)
    batches = expand(library, pack(vector, STEP), capacity)
    assert (len(batches) == 1) == bool(capacity)
    assert_same(vector, batches)


def test_xe2s_body_keeps_every_shape(library):
    """The drawing the X-E2 and X-E2S show, and what packing it is for."""
    from decomp.mods.focalized_ui import gen_fn_diagram as gen
    svg = (gen.HERE / 'fn-diagram/xe2s.svg').read_text()
    vector = gen.body_painted(compile_svg(svg))
    blob = gen.packed(vector)
    batches = expand(library, blob)
    assert_same(vector, batches)
    ordinary = len(vector.serialize())
    assert len(blob) * 3 < ordinary
    # The buffer a draw borrows stays small beside the drawing.
    assert struct.unpack_from('<I', blob, 56 + 36 + 64)[0] * 8 < ordinary


def test_other_readers_see_an_empty_drawing(library):
    vector = compile_svg(SVG)
    packed = GVFF.parse(pack(vector, STEP))
    assert packed.paths == [] and packed.bounds == vector.bounds
    ordinary = vector.serialize()
    assert not library.FM_PackedArtwork_find(ctypes.create_string_buffer(ordinary, len(ordinary)))


def test_refuses_what_packing_would_change():
    vector = compile_svg(SVG.replace('10.25', '10.253'))
    with pytest.raises(PackError, match='multiple'):
        pack(vector, STEP)
    vector = compile_svg(SVG)
    vector.paths[1].words[0] = 3
    with pytest.raises(PackError, match='share one record'):
        pack(vector, STEP)
