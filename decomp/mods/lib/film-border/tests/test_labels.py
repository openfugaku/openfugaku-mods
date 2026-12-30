"""The edge strings of lib/film-border (FM_Border_labels)."""
import ctypes as ct

from decomp.mods.lib.film_border.tests import film_border_host as host
from tools.ctest.ninja import HostBuilder, HostLink, HostObject


def labels(conversion, frame=12, limit=95, film=b"CLASSIC CHROME", recipe=None):
    objects = (HostObject(host.LIB / "labels.c", ("-fPIC", "-O2", "-Wall", "-Wextra", "-Werror"),
                          (host.LIB / "include",), optional_warnings=False),)
    library = ct.CDLL(str(HostBuilder(host.ROOT, cc="cc").build_library(HostLink("border_labels", objects))))
    library.FM_Border_labels.argtypes = [ct.c_int, ct.c_uint, ct.c_uint] + [ct.c_char_p] * 4
    library.FM_Border_labels.restype = None
    top, bottom = ct.create_string_buffer(96), ct.create_string_buffer(96)
    library.FM_Border_labels(conversion, frame, limit, film, recipe, top, bottom)
    return top.value, bottom.value


def test_framed():
    assert labels(0) == (b"\x01 12", b"CLASSIC CHROME \x01 12A")
    assert labels(0, frame=3, recipe=b"KODACHROME") == (b"\x01 3", b"CLASSIC CHROME \x01 3A  KODACHROME \x01 3A")
    assert labels(0, limit=30, recipe=b"KODACHROME")[1] == b"CLASSIC CHROME \x01 12A"


def test_conversion():
    assert labels(1) == (b"12  \x01  12A", b"CLASSIC CHROME  12A \x01")
    assert labels(1, film=b"FUJIFILM", recipe=b"")[1] == b"FUJIFILM  12A \x01"
    assert labels(1, recipe=b"KODACHROME")[1] == b"CLASSIC CHROME  12A \x01|KODACHROME  12A \x01"


def test_long_names_are_cut_inside_the_buffer():
    assert labels(1, film=b"A" * 200)[1] == b"A" * 95
