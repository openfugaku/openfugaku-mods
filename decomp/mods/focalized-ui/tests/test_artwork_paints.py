"""Every stock Q/Focalized place paints the camera's own three colors.

Focalized_x70PrepareVector is the camera's Focal_Artwork preparation: it
names the three colors for a stock vector's place, and stock's gradient
mapper applies them as it sets each paint. The preview's shim calls
x70_vectors_prepare_paints with the same colors.
"""
import ctypes
import os
from pathlib import Path
import struct
import sys

import pytest

from tools import fdl, gvff
from tools.ctest.ninja import HostBuilder, HostGenerator, HostLink, HostObject
from tools.focalized_ui.host_recipes import COMMON_FLAGS, common_include_dirs

MOD = Path(__file__).resolve().parents[1]
ROOT = MOD.parents[2]

NONE, MENU, INDICATOR, STATUS, STATUS_INFO = range(5)

PLACES = {
    MENU: ((255, 255, 255, 255), (0, 0, 0, 0), (0, 0, 0, 0)),
    INDICATOR: ((255, 255, 0, 255), (255, 255, 0, 0), (255, 255, 0, 0)),
    STATUS: ((255, 255, 255, 255), (0, 0, 0, 0), (0, 0, 0, 204)),
    STATUS_INFO: ((100, 100, 100, 255), (100, 100, 100, 0), (100, 100, 100, 0)),
}

PLACE_IDS = {
    0xff000565: MENU,
    0xff000420: INDICATOR,
    0xff0005db: INDICATOR,
    0xff00046c: INDICATOR,
    0xff000566: INDICATOR,
    0xff00001f: STATUS,
    0xff000022: STATUS,
    0xff0000e7: STATUS,
}

SOURCE = '''
#include "x70_vectors.h"
int Focalized_x70PrepareVector(const struct x70_vector *entry, const void **resource,
                               const struct x70_vector_paints **paints);
#include "artwork_x70_110.c"
__attribute__((visibility("default")))
unsigned int artwork_place(unsigned int id) { return Focalized_stockPlace(id); }
__attribute__((visibility("default")))
unsigned int artwork_paint_set(unsigned int place) { return Focalized_stockPlacePaintSet(place); }
__attribute__((visibility("default")))
void artwork_colors(unsigned int place, unsigned int out[12])
{
    const struct x70_vector_paints *paints = Focalized_stockPlacePaints(place);
    for (unsigned int i = 0; i < 12; ++i) out[i] = 0;
    if (!paints) return;
    const unsigned char *components = (const unsigned char *)paints;
    for (unsigned int i = 0; i < 12; ++i) out[i] = components[i];
}
__attribute__((visibility("default")))
int artwork_prepare(unsigned int id, unsigned int paint_set,
                    const struct x70_vector_paints **paints)
{
    const struct x70_vector entry = {.id = id, .paint_set = (unsigned char)paint_set};
    const void *resource = 0;
    return Focalized_x70PrepareVector(&entry, &resource, paints);
}
__attribute__((visibility("default")))
void artwork_mapping(unsigned int place, float out[24])
{
    const struct x70_vector_paints *paints = Focalized_stockPlacePaints(place);
    for (unsigned int i = 0; i < 24; ++i) out[i] = 0;
    if (paints) x70_vectors_paint_mapping(paints, out);
}
'''


def _library(tmp_path):
    facts = HostGenerator(MOD / 'gen_target_facts.py', 'x70-110',
                          ('target_facts.generated.h',))
    resources = HostGenerator(MOD / 'gen_assets.py', 'x70-110',
                              ('component_assets.c', 'resources.h'))
    diagram = HostGenerator(MOD / 'gen_fn_diagram.py', 'x70-110',
                            ('fn_diagram.h', 'fn_diagram_kind.h'))
    wrapper = tmp_path / 'host_artwork.c'
    wrapper.write_text(SOURCE, encoding='utf-8')
    includes = (*common_include_dirs(ROOT, with_settings=False), facts, resources, diagram)
    flags = (('-Wl,-dead_strip', '-Wl,-exported_symbol,_artwork_place',
              '-Wl,-exported_symbol,_artwork_paint_set',
              '-Wl,-exported_symbol,_artwork_colors',
              '-Wl,-exported_symbol,_artwork_prepare',
              '-Wl,-exported_symbol,_artwork_mapping',
              '-Wl,-exported_symbol,_x70_vectors_paint_mapping')
             if sys.platform == 'darwin' else ('-Wl,--gc-sections',))
    library = HostBuilder(ROOT).build_library(HostLink(
        'stock-artwork-paints',
        (HostObject(wrapper, (*COMMON_FLAGS, '-fvisibility=hidden'), includes),
         HostObject(ROOT / 'decomp/mods/lib/vectors/artwork.c', COMMON_FLAGS, includes),
         HostObject(MOD / 'tests/indicator_artwork_check.c', COMMON_FLAGS, includes)),
        flags))
    lib = ctypes.CDLL(str(library), mode=os.RTLD_LAZY)
    lib.artwork_place.argtypes = [ctypes.c_uint]
    lib.artwork_place.restype = ctypes.c_uint
    lib.artwork_paint_set.argtypes = [ctypes.c_uint]
    lib.artwork_paint_set.restype = ctypes.c_uint
    lib.artwork_colors.argtypes = [ctypes.c_uint, ctypes.POINTER(ctypes.c_uint)]
    lib.artwork_prepare.argtypes = [ctypes.c_uint, ctypes.c_uint,
                                    ctypes.POINTER(ctypes.c_void_p)]
    lib.artwork_prepare.restype = ctypes.c_int
    lib.artwork_mapping.argtypes = [ctypes.c_uint, ctypes.POINTER(ctypes.c_float)]
    lib.x70_vectors_paint_mapping.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_float)]
    lib.x70_vectors_paint_mapping.restype = None
    return lib


@pytest.fixture(scope='module')
def library(tmp_path_factory):
    """One host build for every place check."""
    return _library(tmp_path_factory.mktemp('paints'))


@pytest.fixture(scope='module')
def stock_artwork():
    firmware = fdl.stock_firmware()
    return firmware, gvff.catalog(firmware)


def test_each_stock_place_selects_the_catalog_colors(library):
    lib = library
    for artwork_id, place in PLACE_IDS.items():
        assert lib.artwork_place(artwork_id) == place, hex(artwork_id)
    assert lib.artwork_place(0x00123456) == NONE
    for place, expected in PLACES.items():
        colors = (ctypes.c_uint * 12)()
        lib.artwork_colors(place, colors)
        assert tuple(colors) == sum(expected, ())


def test_each_place_maps_the_three_placeholders(library):
    lib = library
    placeholders = ((0.0, 0.0, 0.0, 1.0), (1.0, 1.0, 1.0, 1.0),
                    (1.0, 0.0, 0.0, 1.0))
    for place, expected in PLACES.items():
        mapping = (ctypes.c_float * 24)()
        lib.artwork_mapping(place, mapping)
        for index, source in enumerate(placeholders):
            assert tuple(mapping[index * 8:index * 8 + 4]) == source
            assert tuple(mapping[index * 8 + 4:index * 8 + 8]) == pytest.approx(
                tuple(channel / 255 for channel in expected[index]))


def test_component_paint_set_outranks_the_artwork_place(library):
    lib = library
    # The component's paint set outranks the artwork's own place.
    set_number = lib.artwork_paint_set(STATUS_INFO)
    assert set_number
    paints = ctypes.c_void_p()
    assert lib.artwork_prepare(0xff00001f, set_number, ctypes.byref(paints)) == 0
    assert tuple(ctypes.string_at(paints, 4)) == PLACES[STATUS_INFO][0]


def test_every_catalog_resource_with_a_place_names_its_colours(library, stock_artwork):
    """Every stock vector the catalog places prepares, whatever its size: the
    colors go to stock's gradient mapper, which reads the resident resource.
    Kind 6 artwork carries its own paints and draws as an image instead."""
    lib = library
    firmware, catalog = stock_artwork
    placed = 0
    for artwork_id in catalog:
        place = lib.artwork_place(artwork_id)
        if place == NONE:
            continue
        paints = ctypes.c_void_p()
        assert lib.artwork_prepare(artwork_id, 0, ctypes.byref(paints)) == 0, hex(artwork_id)
        assert paints.value, hex(artwork_id)
        expected = PLACES[place]
        assert tuple(ctypes.string_at(paints, 12)) == sum(expected, ()), hex(artwork_id)
        gvff.GVFF.parse(catalog[artwork_id].read(firmware))
        placed += 1
    assert placed > len(PLACE_IDS)


def test_a_template_larger_than_the_renderers_copy_names_its_colours(library, stock_artwork):
    """A film simulation badge is 1724 bytes, larger than the renderer's
    stack copy; the mapper path has no such limit."""
    lib = library
    firmware, catalog = stock_artwork
    raw = catalog[0xff00042a].read(firmware)
    assert len(raw) > 512
    paints = ctypes.c_void_p()
    assert lib.artwork_prepare(0xff00042a, 0, ctypes.byref(paints)) == 0
    assert tuple(ctypes.string_at(paints, 4)) == PLACES[MENU][0]


def test_stock_override_indicators_draw_at_native_size_in_yellow(library, stock_artwork):
    firmware, catalog = stock_artwork
    # overlay_select_primary_palette_color reads three-byte RGB entries here.
    palette = tuple(channel / 255 for channel in firmware.read(0x01b416d8 + 8 * 3, 3))
    for resource, box in ((0xff000420, (60, 48)), (0xff0005db, (80, 48)),
                          (0xff00046c, (80, 48)), (0xff000566, (80, 48))):
        mapping = (ctypes.c_float * 24)()
        paints = ctypes.c_void_p()
        assert library.artwork_prepare(resource, 0, ctypes.byref(paints)) == 0
        assert paints.value
        library.x70_vectors_paint_mapping(paints, mapping)
        # Stock draws the fill with palette 8 and derives both other groups
        # as palette 8 at alpha zero (overlay_prepare_drawing_components).
        assert tuple(round(value * 255) for value in mapping[4:7]) == tuple(
            round(channel * 255) for channel in palette)
        assert mapping[7] == 1.0 and mapping[15] == 0.0 and mapping[23] == 0.0
        stock = gvff.GVFF.parse(catalog[resource].read(firmware))
        stock.paths[0].words[0] = 0
        for paint in stock.paints:
            authored = tuple(paint.parameters[:4])
            for index in range(3):
                source = tuple(mapping[index * 8:index * 8 + 4])
                if authored == source:
                    paint.words[2:6] = struct.unpack(
                        '<4I', struct.pack('<4f', *mapping[index * 8 + 4:index * 8 + 8]))
                    break
        actual_image = gvff.render(stock)
        assert actual_image.size == box
        assert actual_image.getchannel('A').getbbox() is not None
