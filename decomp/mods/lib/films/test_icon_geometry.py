"""Built-in film icons: the boot builder writes every icon's GVFF byte for byte.

film_icon_build() (film_icon_build.c) runs on the host over the shared-geometry
tables of every film_svg icon; each zero-filled blob must equal the GVFF
film_svg compiles, so the camera draws the same pixels as the stored blobs did.
"""
import ctypes
from pathlib import Path

from decomp.mods.lib.films import film_icon_geometry
from decomp.mods.lib.films.icon_geometry_host_tables import groups
from tools.ctest.ninja import (HostBuilder, HostGeneratedSource, HostGenerator, HostHeader,
                               HostLink, HostObject)

LIB = Path(__file__).resolve().parent
ROOT = LIB.parents[3]
FLAGS = ('-std=c11', '-Wall', '-Wextra', '-Werror', '-fPIC')


def test_shared_geometry_is_smaller_than_the_blobs():
    icons = groups()
    tables = film_icon_geometry.plan(icons)
    for name, group in tables['groups'].items():
        compact = (len(group['points']) + 2 * len(group['rings']) + len(group['lists'])
                   + 12 * len(group['icons']))
        assert compact * 6 < sum(len(blob) for _, _, blob in icons[name]), name


def test_boot_builder_writes_every_icon_byte_for_byte():
    tables = HostGenerator((LIB / 'icon_geometry_host_tables.py').relative_to(ROOT), None,
                           ('film_icon_tables.c',))
    includes = (HostHeader('fm_event.h', '#define FM_ON(event, handler) void (*event##_handler)(void) = handler;\n'),
                (LIB / 'picker/include').relative_to(ROOT))
    library = HostBuilder(ROOT).build_library(HostLink('film-icon-geometry', (
        HostObject(HostGeneratedSource(tables, 'film_icon_tables.c'), FLAGS, includes),
        HostObject((LIB / 'picker/film_icon_build.c').relative_to(ROOT), FLAGS, includes))))
    built = ctypes.CDLL(str(library))
    for name, icons in groups().items():
        built.film_icon_build(ctypes.byref(ctypes.c_char.in_dll(built, name)))
        for symbol, _, blob in icons:
            stored = ctypes.string_at(ctypes.addressof(ctypes.c_char.in_dll(built, symbol)), len(blob))
            assert stored == blob, symbol
