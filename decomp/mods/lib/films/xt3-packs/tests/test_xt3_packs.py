"""lib/films/xt3-packs: the generated FILM ICONS pack data (host only; needs the registered X-T3
5.11 update). Every pack has a picker (36x36), Q (80x48) and badge (150x42) GVFF per film, equal
to icon_packs.build_blob() on the X-T3's MONOCHROME templates, all const data in the data
region; the output is deterministic and the stock ids name stock icons of the right size."""
import importlib.util
import re
import sys

import pytest

from tools import firmware_registry as registry

HERE = registry.ROOT / 'decomp/mods/lib/films/xt3-packs'
from decomp.mods.lib.films import film_icon_packs as icon_packs  # noqa: E402

REGION_BYTES = 0x40000


def generator():
    spec = importlib.util.spec_from_file_location('xt3_packs_generate', HERE / 'generate.py')
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def header():
    return (HERE / 'include/film_xt3_packs.h').read_text()


def define(name):
    return int(re.search(rf'#define {name} (\d+)', header()).group(1))


def materialized():
    entry = registry.load('xt3-511')
    source = registry.source_path(entry)
    if not source.is_file() or source.stat().st_size != entry['source']['size']:
        pytest.skip('xt3-511 is not materialized')


@pytest.fixture(scope='module')
def built():
    materialized()
    module = generator()
    body, entries = module.stock_catalog('xt3-511')
    return module, body, entries, module.pack_blobs(body, entries)


@pytest.fixture(scope='module')
def generated(tmp_path_factory, built):
    module = built[0]
    out = tmp_path_factory.mktemp('xt3-packs')
    inputs = module.generate(out, 'xt3-511')
    return module, inputs, (out / 'film_xt3_packs.generated.c').read_text()


def test_header_and_generator_agree():
    module = generator()
    assert define('FILM_XT3_PACKS') == len(icon_packs.PACKS) == 2
    assert [name for name, _, _ in icon_packs.PACKS] == ['tiles', 'frames']
    assert define('FILM_XT3_STYLES') == len(module.STYLES) == 3
    assert define('FILM_XT3_PACK_STOCK_FILMS') == len(module.STOCK_FILMS) == 16
    assert define('FILM_XT3_PACK_FILMS') == len(module.FILMS) == 21
    assert define('FILM_XT3_PACK_FIRST_ADDED') == len(module.STOCK_FILMS)
    assert [define(f'FILM_XT3_STYLE_{style.upper()}') for style in module.STYLES] == [0, 1, 2]
    assert set(module.FILMS) <= set(icon_packs.SLUGS) and len(set(module.FILMS)) == 21
    # The added films are lib/films/xt3-icons' films, in its order.
    icons = (registry.ROOT / 'decomp/mods/lib/films/xt3-icons/include/film_xt3_icons.h').read_text()
    added = re.findall(r'X\((\w+)\)', re.search(r'#define FILM_XT3_ICONS\(X\)(.*)', icons).group(1))
    assert [film.replace('-', '_') for film in module.ADDED_FILMS] == added
    assert 'X70_DATA_REGION(film_xt3_packs)' in header()


def test_every_blob_has_its_stock_size_and_format(built):
    module, body, entries, blobs = built
    from tools.gvff import GVFF
    assert len(blobs) == 2 * 21 * 3
    stock = {style: GVFF.parse(entries[icon_packs.XT3_TEMPLATES[style]].read(body)) for style in module.STYLES}
    for (pack, film, style), blob in blobs.items():
        icon = GVFF.parse(blob)
        assert icon.serialize() == blob, (pack, film, style)
        assert tuple(int(v) for v in icon.size) == module.SIZES[style], (pack, film, style)
        assert icon.describe()['version'] == stock[style].describe()['version']
        assert {(p.kind, p.parameters) for p in icon.paints} == {(p.kind, p.parameters) for p in stock[style].paints}
        assert icon.paths[0].segments == bytes([2, 4, 4, 4, 0]) and len(icon.paths) > 1
        assert len(blob) % 4 == 0


def test_blobs_equal_the_reference_builder(built):
    module, body, entries, blobs = built
    templates = icon_packs.check_templates(body, icon_packs.XT3_TEMPLATES, icon_packs.XT3_INK_RECORD, entries)
    for name, key, _ in icon_packs.PACKS:
        for film in module.FILMS:
            paths, q = icon_packs.shape(key, film)
            sizes = {len(blobs[name, film, style]) for style in module.STYLES}
            assert sizes == {icon_packs.blob_size(paths)}, (name, film)
            assert blobs[name, film, 'picker'] == icon_packs.build_blob(
                templates['picker'], 'picker', paths, None, icon_packs.XT3_INK_RECORD)
            assert blobs[name, film, 'q'] == icon_packs.build_blob(
                templates['q'], 'q', paths, q, icon_packs.XT3_INK_RECORD)
            assert blobs[name, film, 'badge'] == icon_packs.build_blob(
                templates['badge'], 'badge', paths, icon_packs.badge_transform(key, film), icon_packs.XT3_INK_RECORD)


def test_badge_ink_lies_in_the_stock_canister_box(built):
    module, _, _, blobs = built
    from tools.gvff import GVFF
    lo, hi = icon_packs.BADGE_BOX
    top, bottom = icon_packs.BADGE_ROWS
    for (pack, film, style), blob in blobs.items():
        if style == 'badge':
            xs, ys = [], []
            for path in GVFF.parse(blob).paths[1:]:
                xs += path.coordinates[0::2]
                ys += [-y for y in path.coordinates[1::2]]
            assert lo <= min(xs) and max(xs) <= hi and top - 0.1 <= min(ys) and max(ys) <= bottom + 0.1, (pack, film)


def test_stock_ids_name_stock_icons_of_each_size(built):
    module, body, entries, _ = built
    seen = set()
    for style, ids in module.STOCK_IDS.items():
        assert len(ids) == 16 and len(set(ids)) == 16
        seen |= {(style, i) for i in ids}
        for index in ids:
            entry = entries[0xff000000 | index]
            assert (entry.width, entry.height, entry.kind) == (*module.SIZES[style], 1), (style, hex(index))
    assert len(seen) == 48


def test_everything_is_const_data_in_the_data_region(generated):
    module, inputs, text = generated
    blobs = re.findall(r'^static const unsigned char (film_xt3_\w+)\[\] __attribute__\(\(aligned\(8\)\)\) '
                       r'FILM_XT3_PACKS_DATA_SECTION = \{$', text, re.M)
    assert len(blobs) == 2 * 21 * 3 and len(set(blobs)) == len(blobs)
    # Every object definition in the file carries the data-region attribute and is const.
    definitions = re.findall(r'^(?!#|/\*|\s|\}|$)[^\n]*= \{$', text, re.M)
    assert len(definitions) == len(blobs) + 2
    assert all('FILM_XT3_PACKS_DATA_SECTION' in line and 'const' in line for line in definitions)
    assert 'section(' not in text and '.data' not in text.replace('0x', '')
    # The pointer table names every blob once, in pack, film, style order.
    table = re.search(r'film_xt3_pack_blobs\[[^=]*= \{(.*?)\n\};', text, re.S).group(1)
    assert re.findall(r'film_xt3_\w+_(?:picker|q|badge)\b', table) == [
        f"film_xt3_{pack}_{film.replace('-', '_')}_{style}"
        for pack, _, _ in icon_packs.PACKS for film in module.FILMS for style in module.STYLES]
    assert 'firmware/xt3/5.11/original/FWUP0019.DAT' in inputs


def test_the_packs_fit_the_data_region_with_the_icons(generated):
    _, _, text = generated
    blobs = re.findall(r'^static const unsigned char film_xt3_\w+\[\][^=]*= \{\n(.*?)\n\};', text, re.M | re.S)
    total = sum(-(-len(re.findall(r'0x[0-9a-f]{2}', body)) // 8) * 8 for body in blobs)
    tables = 2 * 21 * 3 * 4 + 16 * 3 * 4
    # lib/films/xt3-icons puts 12,488 B in the same 256 KB region.
    assert total + tables + 12488 <= REGION_BYTES
    assert total + tables <= 145000 + 2000


def test_generation_is_deterministic(generated, tmp_path):
    module, inputs, text = generated
    assert module.generate(tmp_path, 'xt3-511') == inputs
    assert (tmp_path / 'film_xt3_packs.generated.c').read_text() == text


def test_other_firmware_is_refused(tmp_path):
    from decomp.mods.lib.resources.stock_choice_inputs import StockInputError
    with pytest.raises(StockInputError):
        generator().generate(tmp_path, 'xt20-211')
