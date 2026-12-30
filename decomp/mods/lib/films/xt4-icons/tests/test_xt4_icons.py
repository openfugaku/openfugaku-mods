"""lib/films/xt4-icons: the generated film artwork (host only; needs the registered X-T4 2.12
and X100VI 1.31 updates). Every slug of film_xt4_icons.h gets a picker (36x36), Q (80x48) and
badge (150x42) GVFF declared with XPP_ICON, in the format of the X-T4's stock icons of the same
size; the Q and badge data lie in the data-region section; every X-T4 input is a located row
of the body's mod-symbol fact; the output is deterministic."""
import importlib.util
import json
import re
import sys

import pytest

from tools import firmware_registry as registry
from tools import stock_facts

HERE = registry.ROOT / 'decomp/mods/lib/films/xt4-icons'
FACTS = stock_facts.firmware_file(registry.load('xt4-212'), 'facts.json')
# The X-T4's stock PROVIA icons in each style (I.Q. picker key 0 words 4 and 1, Q list key 0 word
# 4), the format reference, and its MONOCHROME icons (I.Q. MONOCHROME child key 8, Q list key 8),
# the template of Neutral.
PROVIA = {'picker': 0xff0007cb, 'q': 0xff00085e, 'badge': 0xff000999}
MONOCHROME = {'picker': 0xff000928, 'q': 0xff00086b, 'badge': 0xff000927}


def generator():
    spec = importlib.util.spec_from_file_location('xt4_icons_generate', HERE / 'generate.py')
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def header():
    return (HERE / 'include/film_xt4_icons.h').read_text()


def header_slugs():
    return re.findall(r'X\((\w+)\)', re.search(r'#define FILM_XT4_ICONS\(X\)(.*)', header()).group(1))


def materialized():
    for firmware in ('xt4-212', 'x100vi-131'):
        entry = registry.load(firmware)
        source = registry.source_path(entry)
        if not source.is_file() or source.stat().st_size != entry['source']['size']:
            pytest.skip(f'{firmware} is not materialized')


def arrays(text):
    """{name: (placed in the data section, bytes)} of the generated GVFF arrays."""
    return {name: ('FILM_XT4_ICONS_DATA_SECTION' in attributes, bytes(int(b, 16) for b in re.findall(r'0x([0-9a-f]{2})', body)))
            for name, attributes, body in re.findall(r'static const unsigned char film_xt4_(\w+)_gvff\[\]([^=]*)= \{(.*?)\};',
                                                     text, re.S)}


@pytest.fixture(scope='module')
def generated(tmp_path_factory):
    materialized()
    module = generator()
    out = tmp_path_factory.mktemp('xt4-icons')
    inputs = module.generate(out, 'xt4-212')
    return module, inputs, (out / 'film_xt4_icons.generated.c').read_text()


def located():
    return json.loads(FACTS.read_text())['facts']['mod_symbols']['value']['symbols']


def test_header_and_generator_name_the_same_slugs_and_section():
    module = generator()
    assert header_slugs() == [slug.replace('-', '_') for slug in module.SLUGS]
    assert 'FILM_XT4_ICONS_DATA_SECTION ".x70mod.data_region.film_xt4_icons"' in header()
    for style in module.SIZES:
        assert f'film_xt4_##slug##_{style}_icon' in header()


def test_labels_use_the_declared_icons():
    labels = (registry.ROOT / 'decomp/mods/lib/films/three-film-choice/include/film_labels_xt4.generated.c').read_text()
    rows = re.findall(r'\{ &film_xt4_name_(\w+), &film_xt4_description_\w+, FILM_XT4_ARTWORK\((\w+)\) \}', labels)
    assert rows and all(name == icon for name, icon in rows)
    assert [name for name, _ in rows] == header_slugs()


def test_the_generator_reads_located_rows_only():
    """The getter split and both templates come from the fact's located rows: icon_width's
    renumbered id (the main table's last id 0xe83) and its bound, the I.Q. MONOCHROME child's
    key 8 and the Q list's key 8."""
    materialized()
    module = generator()
    rows = located()
    width = rows['icon_width']
    assert width['locator'] == 'xp4_sibling_units' and width['address'] == 0x03D2AFE4
    renumbered, = width['evidence']['renumbered']
    assert (renumbered['reference'], renumbered['target']) == (0xFF000CDB, 0xFF000E83)
    assert (rows['icon_table']['address'], rows['icon_last_table']['address']) == (0x001E8EBC, 0x0074A140)
    films = module.load('film_sims_xpp_generate', registry.ROOT / 'decomp/mods/lib/films/picker/xpp/generate.py')
    fw = films.Firmware('xt4-212', 0xa0000)
    assert fw.u32(width['address'] + 0x0c)[0] == 0xE3002E84                # movw r2, #0xe84
    mono = module.record(fw, rows['recmenu_fsim_mono_table']['address'], None, None, module.MONOCHROME_KEY)
    quick = module.record(fw, None, rows['quickmenu_fsim_rows']['address'],
                          rows['quickmenu_fsim_resources']['address'], module.MONOCHROME_KEY)
    assert (mono[4], quick[4], mono[1]) == tuple(MONOCHROME.values())
    provia = module.record(fw, rows['recmenu_fsim_table']['address'], None, None, 0)
    provia_q = module.record(fw, None, rows['quickmenu_fsim_rows']['address'], rows['quickmenu_fsim_resources']['address'], 0)
    assert (provia[4], provia_q[4], provia[1]) == tuple(PROVIA.values())


def test_every_film_has_each_icon_at_its_stock_size(generated):
    module, inputs, text = generated
    declared = re.findall(r'XPP_ICON\(film_xt4_(\w+)_(picker|q|badge)_icon, (\d+), (\d+), film_xt4_\1_\2_gvff\);', text)
    assert sorted((slug, style) for slug, style, _, _ in declared) == sorted(
        (slug, style) for slug in header_slugs() for style in module.SIZES)
    assert module.SIZES == {'picker': (36, 36), 'q': (80, 48), 'badge': (150, 42)}
    for slug, style, width, height in declared:
        assert (int(width), int(height)) == module.SIZES[style], (slug, style)
    assert str(stock_facts.firmware_file(registry.load('xt4-212'), 'facts.json').relative_to(registry.ROOT)) in inputs and 'firmware/x100vi/1.31/original/FPUPDATE.DAT' in inputs


def test_icons_match_the_stock_format(generated):
    """Each icon is a GVFF of the same version, palette and background record as the X-T4's stock
    PROVIA icon of its style, sized to its record; Q and badge data lie in the data section; the
    X100VI films are not the MONOCHROME artwork Neutral is cut from."""
    module, _, text = generated
    from tools.film_sim_recipes import Firmware as RegionFirmware
    from tools.gvff import GVFF, catalog_from_layout
    films = module.load('film_sims_xpp_generate', registry.ROOT / 'decomp/mods/lib/films/picker/xpp/generate.py')
    rows = located()
    body = RegionFirmware.from_regions([(0, films.Firmware('xt4-212', 0xa0000).ram)], tables={})
    entries = catalog_from_layout(body, dict(table=rows['icon_table']['address'],
                                             final_table=rows['icon_last_table']['address'],
                                             final_first_index=0xe84, last_index=0xe84, kind_bytes=1))
    data = arrays(text)
    assert len(data) == len(header_slugs()) * len(module.SIZES)
    for style, key in PROVIA.items():
        entry = entries[key]
        assert (entry.width, entry.height, entry.kind) == (*module.SIZES[style], 1)
        stock = GVFF.parse(entry.read(body))
        palette = {(p.kind, p.parameters) for p in stock.paints}
        mono = entries[MONOCHROME[style]].read(body)
        for slug in header_slugs():
            placed, blob = data[f'{slug}_{style}']
            assert placed == (style in module.DATA_STYLES), (slug, style)
            assert blob != entry.read(body) and blob != mono, (slug, style)
            icon = GVFF.parse(blob)
            assert tuple(int(v) for v in icon.size) == module.SIZES[style], (slug, style)
            assert icon.describe()['version'] == stock.describe()['version'], (slug, style)
            assert {(p.kind, p.parameters) for p in icon.paints} == palette, (slug, style)
            assert icon.paths[0].segments == stock.paths[0].segments == bytes([2, 4, 4, 4, 0]), (slug, style)


def test_generation_is_deterministic(generated, tmp_path):
    module, inputs, text = generated
    assert module.generate(tmp_path, 'xt4-212') == inputs
    assert (tmp_path / 'film_xt4_icons.generated.c').read_text() == text


def test_other_firmware_is_refused(tmp_path):
    from decomp.mods.lib.resources.stock_choice_inputs import StockInputError
    with pytest.raises(StockInputError):
        generator().generate(tmp_path, 'xt3-511')


def test_the_xe4_artwork_is_the_xt4s(generated, tmp_path):
    """The X-E4 2.01's MONOCHROME icons and the X100VI's give the X-T4's artwork byte for byte, from the
    X-E4's own icon tables (its target's symbols)."""
    entry = registry.load('xe4-201')
    source = registry.source_path(entry)
    if not source.is_file() or source.stat().st_size != entry['source']['size']:
        pytest.skip('xe4-201 is not materialized')
    module, _, text = generated
    inputs = module.generate(tmp_path, 'xe4-201')
    assert (tmp_path / 'film_xt4_icons.generated.c').read_text() == text
    assert 'decomp/mods/targets/xe4-201.json' in inputs and 'firmware/xt4/2.12/facts.json' not in inputs
