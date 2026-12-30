"""lib/films/xt3-icons: the generated film artwork (host only; needs the registered X-T3 5.11
and X100VI 1.31 updates). Every slug of film_xt3_icons.h gets a picker (36x36), Q (80x48) and
badge (150x42) GVFF declared with XPP_ICON, in the format of the X-T3's stock icons of the same
size; the Q and badge data lie in the data-region section; the output is deterministic."""
import importlib.util
import json
import re
import sys

import pytest

from tools import firmware_registry as registry

HERE = registry.ROOT / 'decomp/mods/lib/films/xt3-icons'
# The X-T3's stock PROVIA icons in each style (I.Q. picker record 0x137c3b0 words 4 and 1, Q list
# 0x136ded8 word 4): the format reference.
PROVIA = {'picker': 0xff000737, 'q': 0xff0007ac, 'badge': 0xff0008f5}


def generator():
    spec = importlib.util.spec_from_file_location('xt3_icons_generate', HERE / 'generate.py')
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def header():
    return (HERE / 'include/film_xt3_icons.h').read_text()


def header_slugs():
    return re.findall(r'X\((\w+)\)', re.search(r'#define FILM_XT3_ICONS\(X\)(.*)', header()).group(1))


def materialized():
    for firmware in ('xt3-511', 'x100vi-131'):
        entry = registry.load(firmware)
        source = registry.source_path(entry)
        if not source.is_file() or source.stat().st_size != entry['source']['size']:
            pytest.skip(f'{firmware} is not materialized')


def arrays(text):
    """{name: (placed in the data section, bytes)} of the generated GVFF arrays."""
    return {name: ('FILM_XT3_ICONS_DATA_SECTION' in attributes, bytes(int(b, 16) for b in re.findall(r'0x([0-9a-f]{2})', body)))
            for name, attributes, body in re.findall(r'static const unsigned char film_xt3_(\w+)_gvff\[\]([^=]*)= \{(.*?)\};',
                                                     text, re.S)}


@pytest.fixture(scope='module')
def generated(tmp_path_factory):
    materialized()
    module = generator()
    out = tmp_path_factory.mktemp('xt3-icons')
    inputs = module.generate(out, 'xt3-511')
    return module, inputs, (out / 'film_xt3_icons.generated.c').read_text()


def test_header_and_generator_name_the_same_slugs_and_section():
    module = generator()
    assert header_slugs() == [slug.replace('-', '_') for slug in module.SLUGS]
    assert re.search(r'#define FILM_XT3_ICONS_DATA_SECTION "([^"]+)"', header()).group(1) == module.DATA_SECTION
    for style in module.SIZES:
        assert f'film_xt3_##slug##_{style}_icon' in header()


def test_labels_use_the_declared_icons():
    labels = (registry.ROOT / 'decomp/mods/lib/films/xt3-choice/include/film_labels_xt3.generated.c').read_text()
    rows = re.findall(r'\{ &film_xt3_name_(\w+), &film_xt3_description_\w+, '
                      r'(?:XPP_ICON_WORD\(film_xt3_(\w+)_picker_icon\),|FILM_XT3_ARTWORK\((\w+)\))', labels)
    rows = [(name, picker or artwork) for name, picker, artwork in rows]
    assert rows and all(name == icon for name, icon in rows)
    assert [name for name, _ in rows] == header_slugs()


def test_every_film_has_each_icon_at_its_stock_size(generated):
    module, inputs, text = generated
    declared = re.findall(r'XPP_ICON\(film_xt3_(\w+)_(picker|q|badge)_icon, (\d+), (\d+), film_xt3_\1_\2_gvff\);', text)
    assert sorted((slug, style) for slug, style, _, _ in declared) == sorted(
        (slug, style) for slug in header_slugs() for style in module.SIZES)
    assert module.SIZES == {'picker': (36, 36), 'q': (80, 48), 'badge': (150, 42)}
    for slug, style, width, height in declared:
        assert (int(width), int(height)) == module.SIZES[style], (slug, style)
    assert 'firmware/xt3/5.11/original/FWUP0019.DAT' in inputs and 'firmware/x100vi/1.31/original/FPUPDATE.DAT' in inputs


def test_icons_match_the_stock_format(generated):
    """Each icon is a GVFF of the same version, palette and background record as the X-T3's stock
    PROVIA icon of its style, sized to its record; Q and badge data lie in the data section."""
    module, _, text = generated
    from tools.film_sim_recipes import Firmware as RegionFirmware
    from tools.gvff import GVFF, catalog_from_layout
    films = module.load('film_sims_xpp_generate', registry.ROOT / 'decomp/mods/lib/films/picker/xpp/generate.py')
    symbols = {k: int(v, 16) for k, v in json.loads(
        (registry.ROOT / 'decomp/mods/targets/xt3-511.json').read_text())['symbols'].items()}
    body = RegionFirmware.from_regions([(0, films.Firmware('xt3-511', 0xa0000).ram)], tables={})
    entries = catalog_from_layout(body, dict(table=symbols['icon_table'], final_table=symbols['icon_last_table'],
                                             final_first_index=module.LAST_FIRST, last_index=module.STOCK_BOUND,
                                             kind_bytes=1))
    data = arrays(text)
    assert len(data) == len(header_slugs()) * len(module.SIZES)
    for style, key in PROVIA.items():
        entry = entries[key]
        assert (entry.width, entry.height, entry.kind) == (*module.SIZES[style], 1)
        stock = GVFF.parse(entry.read(body))
        palette = {(p.kind, p.parameters) for p in stock.paints}
        for slug in header_slugs():
            placed, blob = data[f'{slug}_{style}']
            assert placed == (style in module.DATA_STYLES), (slug, style)
            icon = GVFF.parse(blob)
            assert tuple(int(v) for v in icon.size) == module.SIZES[style], (slug, style)
            assert icon.describe()['version'] == stock.describe()['version'], (slug, style)
            # Solid paints (VG_PAINT_TYPE_COLOR) in the stock palette: red outline, black ink, white
            # background. The raw word +0x20 is build-tool residue and differs between stock icons.
            assert {(p.kind, p.parameters) for p in icon.paints} == palette, (slug, style)
            assert icon.paths[0].segments == stock.paths[0].segments == bytes([2, 4, 4, 4, 0]), (slug, style)


def test_generation_is_deterministic(generated, tmp_path):
    module, inputs, text = generated
    assert module.generate(tmp_path, 'xt3-511') == inputs
    assert (tmp_path / 'film_xt3_icons.generated.c').read_text() == text


def test_other_firmware_is_refused(tmp_path):
    from decomp.mods.lib.resources.stock_choice_inputs import StockInputError
    with pytest.raises(StockInputError):
        generator().generate(tmp_path, 'xt20-211')
