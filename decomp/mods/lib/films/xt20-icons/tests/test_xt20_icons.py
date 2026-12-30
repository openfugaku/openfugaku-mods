"""lib/films/xt20-icons: the generated film artwork (host only, reads no firmware). Every slug of
film_xt20_icons.h gets a picker (36x36), Q (80x48) and badge (150x42) GVFF declared with XPP_ICON,
compiled from our own SVG drawings; the data stays in the mod region; the output is deterministic."""
import importlib.util
import re

import pytest

from decomp.mods.lib.films import film_svg
from tools import firmware_registry as registry
from tools.gvff import GVFF

HERE = registry.ROOT / 'decomp/mods/lib/films/xt20-icons'


def generator():
    spec = importlib.util.spec_from_file_location('xt20_icons_generate', HERE / 'generate.py')
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def header():
    return (HERE / 'include/film_xt20_icons.h').read_text()


def header_slugs():
    return re.findall(r'X\((\w+)\)', re.search(r'#define FILM_XT20_ICONS\(X\)(.*)', header()).group(1))


def arrays(text):
    """{name: (placed in the data section, bytes)} of the generated GVFF arrays."""
    return {name: ('FILM_XT20_ICONS_DATA_SECTION' in attributes, bytes(int(b, 16) for b in re.findall(r'0x([0-9a-f]{2})', body)))
            for name, attributes, body in re.findall(r'static const unsigned char film_xt20_(\w+)_gvff\[\]([^=]*)= \{(.*?)\};',
                                                     text, re.S)}


@pytest.fixture(scope='module')
def generated(tmp_path_factory):
    module = generator()
    out = tmp_path_factory.mktemp('xt20-icons')
    inputs = module.generate(out, 'xt20-211')
    return module, inputs, (out / 'film_xt20_icons.generated.c').read_text()


def test_header_and_generator_name_the_same_slugs_and_section():
    module = generator()
    assert header_slugs() == [slug.replace('-', '_') for slug in module.SLUGS]
    assert re.search(r'#define FILM_XT20_ICONS_DATA_SECTION "([^"]+)"', header()).group(1) == module.DATA_SECTION
    for style in film_svg.STYLE_SIZES:
        assert f'film_xt20_##slug##_{style}_icon' in header()


def test_labels_use_the_declared_icons():
    labels = (registry.ROOT / 'decomp/mods/lib/films/xt20-choice/include/film_labels_xt20.generated.c').read_text()
    rows = re.findall(r'\{ &film_xt20_name_(\w+), &film_xt20_description_\w+, FILM_XT20_ARTWORK\((\w+)\) \}', labels)
    assert rows and all(name == icon for name, icon in rows)
    assert [name for name, _ in rows] == header_slugs()


def test_xpro2_q_payload_is_only_the_authored_classic_neg_tile(tmp_path):
    inputs = generator().generate(tmp_path, 'xpro2-511')
    assert 'decomp/mods/lib/films/icons/classic-neg-q.svg' in inputs
    assert not any(name.startswith('firmware/') for name in inputs)
    text = (tmp_path / 'film_xt20_icons.generated.c').read_text()
    assert text.startswith('const unsigned char film_classic_neg_q_gvff[]')
    blob = bytes(int(b, 16) for b in re.findall(r'0x([0-9a-f]{2})', text))
    assert blob == film_svg.compile_icon('classic-neg', 'q')[2]
    assert GVFF.parse(blob).size == (80, 48)


def test_every_film_has_each_icon_at_its_stock_size(generated):
    module, inputs, text = generated
    declared = re.findall(r'XPP_ICON\(film_xt20_(\w+)_(picker|q|badge)_icon, (\d+), (\d+), film_xt20_\1_\2_gvff\);', text)
    assert sorted((slug, style) for slug, style, _, _ in declared) == sorted(
        (slug, style) for slug in header_slugs() for style in film_svg.STYLE_SIZES)
    assert film_svg.STYLE_SIZES == {'picker': (36, 36), 'q': (80, 48), 'badge': (150, 42)}
    for slug, style, width, height in declared:
        assert (int(width), int(height)) == film_svg.STYLE_SIZES[style], (slug, style)
    assert not any(name.startswith('firmware/') for name in inputs)


def test_every_icon_is_our_drawing_in_the_stock_role_layout(generated):
    """Each linked vector is the compiled SVG of its film, with the plate and ink paths and the three
    palette keys of the stock film icons, so the camera recolors it like its own."""
    module, inputs, text = generated
    data = arrays(text)
    assert len(data) == len(header_slugs()) * len(film_svg.STYLE_SIZES)
    for slug in module.SLUGS:
        artwork = module.ARTWORK.get(slug, slug)
        for style, size in film_svg.STYLE_SIZES.items():
            assert f'decomp/mods/lib/films/icons/{artwork}-{style}.svg' in inputs
            placed, blob = data[f"{slug.replace('-', '_')}_{style}"]
            assert placed == (style in module.DATA_STYLES), (slug, style)
            assert blob == film_svg.compile_icon(artwork, style)[2], (slug, style)
            icon = GVFF.parse(blob)
            assert tuple(int(v) for v in icon.size) == size, (slug, style)
            assert (len(icon.paths), len(icon.paints)) == (2, 3), (slug, style)
            assert icon.paths[0].segments == bytes([2, 4, 4, 4, 0]), (slug, style)


def test_generation_is_deterministic(generated, tmp_path):
    module, inputs, text = generated
    assert module.generate(tmp_path, 'xt20-211') == inputs
    assert (tmp_path / 'film_xt20_icons.generated.c').read_text() == text


def test_every_body_gets_the_same_artwork(generated, tmp_path):
    module, inputs, text = generated
    for firmware in module.BODIES:
        assert module.generate(tmp_path / firmware, firmware) == inputs
        assert (tmp_path / firmware / 'film_xt20_icons.generated.c').read_text() == text


def test_other_firmware_is_refused(tmp_path):
    from decomp.mods.lib.resources.stock_choice_inputs import StockInputError
    with pytest.raises(StockInputError):
        generator().generate(tmp_path, 'xt3-511')
