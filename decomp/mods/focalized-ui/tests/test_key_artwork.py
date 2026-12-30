"""Stock square keys keep their exact paths while swapping plate and ink."""
import ctypes
from pathlib import Path

from tools import fdl, gvff
from tools.ctest.ninja import HostBuilder
from tools.focalized_ui.host_recipes import artwork_library

ROOT = Path(__file__).resolve().parents[4]


def test_stock_square_keys_preserve_geometry_and_invert_palette():
    library = HostBuilder(ROOT).build_library(artwork_library(ROOT))
    prepare = ctypes.CDLL(str(library)).x70_vectors_prepare_key
    prepare.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint,
                        ctypes.POINTER(ctypes.c_void_p)]
    prepare.restype = ctypes.c_int
    firmware = fdl.stock_firmware()
    catalog = gvff.catalog(firmware)
    for resource in (0xff00003a, 0xff00003b, 0xff00003c,
                     0xff000042, 0xff000043, 0xff000044):
        raw = catalog[resource].read(firmware)
        source = ctypes.create_string_buffer(raw)
        output = ctypes.create_string_buffer(1536)
        pointer = ctypes.c_void_p()
        assert prepare(source, output, len(output), ctypes.byref(pointer)) == 0
        before = gvff.GVFF.parse(raw)
        after = gvff.GVFF.parse(ctypes.string_at(pointer, len(raw)))
        assert before.bounds == after.bounds and before.paths == after.paths
        assert after.paints[0].parameters[:4] == (1., 1., 1., 1.)
        assert after.paints[1].parameters[:4] == (1., 1., 1., 1.)
        assert after.paints[2].parameters[:4] == (0., 0., 0., 1.)
        assert source.raw[:len(raw)] == raw
        assert prepare(source, output, len(raw) - 1, ctypes.byref(pointer)) == -1
