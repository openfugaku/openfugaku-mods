"""lib/films/xt3-icons/xpro3-200-xp4: the X-Pro3 2.00 SUB MONITOR film boxes (host only; the generated output needs the
registered X-Pro3 2.00 update). submon/<slug>.png holds the 176x176 box of every added film (BOXED: film-sims' nine and
KO's film sims' eight) in the panel's eight colours, with no stock pixels; the generator writes them in the stock cdot
glyph format (88 bytes a row, high nibble first) packed with LZ4 (submon.c unpacks the current one), stamps stock's "WB"
label on the drawn boxes and draws ETERNA BLEACH BYPASS over stock's ETERNA box."""
import importlib.util
import json
import re

import lz4.block
import pytest
from PIL import Image

from tools import firmware_registry as registry

HERE = registry.ROOT / 'decomp/mods/lib/films/xt3-icons/xpro3-200-xp4'
HEADER = registry.ROOT / 'decomp/mods/lib/films/xt3-icons/include/film_xe4_icons.h'


def generator():
    spec = importlib.util.spec_from_file_location('film_xpro3_icons', HERE / 'generate.py')
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def nibbles(blob):
    return [[blob[y * 88 + x // 2] >> (4 if x % 2 == 0 else 0) & 15 for x in range(176)] for y in range(176)]


def test_every_film_has_a_box_in_the_panel_colours():
    module = generator()
    header = HEADER.read_text()

    def listed(macro):
        return [slug.replace('_', '-')
                for slug in re.findall(r'X\((\w+)\)', re.search(rf'#define {macro}\(X\)((?:.*\\\n)*.*)', header).group(1))]
    assert listed('FILM_XE4_BOXED') == module.BOXED
    assert int(re.search(r'#define FILM_XE4_BOXES (\d+)', header).group(1)) == len(module.BOXED)
    assert module.BOXED == module.SLUGS                                   # every added film has a box
    assert re.search(r'#define FILM_XE4_ICONS\(X\) FILM_XE4_BOXED\(X\)\n', header)
    assert sorted(path.stem for path in (HERE / 'submon').glob('*.png')) == sorted(module.BOXED)
    assert module.DRAWN | set(module.OVER_STOCK) <= set(module.BOXED)
    for slug in module.BOXED:
        image = Image.open(HERE / 'submon' / f'{slug}.png').convert('RGBA')
        assert image.size == (176, 176), slug
        colours = {colour for _, colour in image.getcolors(176 * 176)}
        transparent = {colour for colour in colours if colour[3] == 0}
        assert {colour[:3] for colour in colours - transparent} <= set(module.PANEL), slug
        # Only a box drawn over a stock box has transparent pixels, and they carry no colour (no stock pixels).
        assert transparent <= ({(0, 0, 0, 0)} if slug in module.OVER_STOCK else set()), slug


@pytest.fixture(scope='module')
def generated(tmp_path_factory):
    entry = registry.load('xpro3-200')
    source = registry.source_path(entry)
    if not source.is_file() or source.stat().st_size != entry['source']['size']:
        pytest.skip('xpro3-200 is not materialized')
    module = generator()
    out = tmp_path_factory.mktemp('xpro3-icons')
    module.generate(out, 'xpro3-200')
    text = (out / 'film_xpro3_icons.generated.c').read_text()
    packed = {name: bytes(int(b, 16) for b in re.findall(r'0x([0-9a-f]{2})', body))
              for name, body in re.findall(r'\nstatic const unsigned char film_xe4_(\w+)_submon\[\] '
                                           r'__attribute__\(\(aligned\(4\)\)\) = \{(.*?)\};', text, re.S)}
    table = re.search(r'film_xe4_submon_boxes\[FILM_XE4_BOXES\] = \{(.*?)\};', text, re.S).group(1)
    # The table lists the packed arrays in key order, each with its size.
    assert re.findall(r'\{film_xe4_(\w+)_submon, sizeof film_xe4_\1_submon\}', table) == [
        slug.replace('-', '_') for slug in module.BOXED]
    boxes = {name.replace('_', '-'): lz4.block.decompress(blob, uncompressed_size=88 * 176)
             for name, blob in packed.items()}
    fw = module.load('film_sims_xpp_generate', registry.ROOT / 'decomp/mods/lib/films/picker/xpp/generate.py').Firmware('xpro3-200', 0xa0000)
    table = int(json.loads((registry.ROOT / 'decomp/mods/targets/xpro3-200-xp4.json').read_text())['symbols']['cdot_glyph_table'], 16)
    return module, boxes, fw, table


def test_boxes_are_stock_glyph_pixels_of_their_png(generated):
    module, boxes, fw, table = generated
    assert sorted(boxes) == sorted(module.BOXED)
    provia = module.stock_box(fw, table, module.PROVIA_BOX)
    x0, y0, x1, y1 = module.WB_LABEL
    label = {(x, y) for y in range(y0, y1) for x in range(x0, x1) if provia[y][x] == 0xe}
    assert 20 < len(label) < 200                     # the two letters
    for slug, blob in boxes.items():
        assert len(blob) == 88 * 176, slug
        rows = nibbles(blob)
        image = Image.open(HERE / 'submon' / f'{slug}.png').convert('RGBA').load()
        for y in range(176):
            for x in range(176):
                r, g, b, a = image[x, y]
                if slug in module.DRAWN and (x, y) in label:
                    assert rows[y][x] == 0xe, (slug, x, y)
                elif a:
                    assert rows[y][x] == module.PANEL[r, g, b], (slug, x, y)


def test_bleach_bypass_is_eterna_with_its_name_moved_up(generated):
    module, boxes, fw, table = generated
    eterna = module.stock_box(fw, table, module.ETERNA_BOX)
    rows = nibbles(boxes['bleach-bypass'])
    assert rows[:57] == eterna[:57]                  # stock's top band and WB label
    assert rows[57:88] == eterna[61:92]              # the name, 4 rows up
    assert all(v == 0 for row in rows[114:] for v in row)      # dark bottom: stock's ISO in white stays readable


SUBMON_C = registry.ROOT / 'decomp/mods/lib/films/picker/xpro3-200-xp4/submon.c'


def submon_constant(name):
    return int(re.search(rf'\b{name} = (0x[0-9a-f]+|\d+)', SUBMON_C.read_text()).group(1), 0)


# Stock's ISO label starts at x 49 with a four-digit ISO, 20 px further left for each further digit (emulator walk bat3;
# the owner's camera at ISO 12800): x 29 at five digits. Its rows, with the ISO value's, are y 133..168.
ISO_LABEL_X_FIVE_DIGITS = 29
ISO_ROWS = (133, 168)


def test_battery_corner_takes_the_ink_that_shows(generated):
    """submon.c draws stock's STANDARD battery glyph (submon_battery_glyphs), stood upright, in the bottom left corner
    of every film box: the glyph's white pixels in white, or in black on the BLACK_TEXT boxes, its magenta pixels as
    the box's own. It is centred left of stock's ISO label at a five-digit ISO and on the ISO rows; each box's corner
    must contrast with its ink, and every glyph must be the 33x18 white-on-magenta set."""
    module, boxes, fw, table = generated
    symbols = json.loads((registry.ROOT / 'decomp/mods/targets/xpro3-200-xp4.json').read_text())['symbols']
    records = fw.ram[int(symbols['submon_battery_glyphs'], 16):][:8 * 4]
    glyphs = [records[i + 2] | records[i + 3] << 8 for i in range(0, 32, 4)] + [submon_constant('AC_GLYPH')]
    assert glyphs[:8] == [0x34, 0x32, 0x30, 0x2e, 0x2c, 0x2c, 0x49, 0x47]
    x0, y0 = submon_constant('BATTERY_X'), submon_constant('BATTERY_Y')
    width, height = submon_constant('BATTERY_W'), submon_constant('BATTERY_H')
    assert (width, height) == (submon_constant('GLYPH_H'), submon_constant('GLYPH_W'))     # upright
    assert abs(x0 - (ISO_LABEL_X_FIVE_DIGITS - x0 - width)) <= 1 and x0 % 2 == 0
    assert abs((y0 - ISO_ROWS[0]) - (ISO_ROWS[1] - (y0 + height - 1))) <= 1
    for glyph in glyphs:
        w, h, data = fw.u32(table + 12 * glyph, 3)
        assert (w, h) == (height, width), hex(glyph)
        stride = (w + 1) // 2
        pixels = {fw.ram[data + y * stride + x // 2] >> (4 if x % 2 == 0 else 0) & 15 for y in range(h) for x in range(w)}
        assert pixels == {0xa, 0xe}, hex(glyph)

    define = re.search(r'#define BLACK_TEXT \((.*?)\)\n', SUBMON_C.read_text(), re.S).group(1)
    black = {int(box, 16) for box in re.findall(r'BOX_BIT\((0x[0-9a-f]+)\)', define)}
    first, last = submon_constant('FIRST_BOX'), submon_constant('LAST_BOX')
    assert black <= set(range(first, last + 1))

    def corner(rows):
        return {rows[y][x] for y in range(y0, y0 + height) for x in range(x0, x0 + width)}

    for box in range(first, last + 1):
        ink = 0 if box in black else 0xe
        assert ink not in corner(module.stock_box(fw, table, box)), hex(box)
    for slug, blob in boxes.items():                 # the added films' boxes take white
        assert 0xe not in corner(nibbles(blob)), slug


def test_iso_labels_are_the_40x40_glyphs_submon_c_drops(generated):
    """SUB MONITOR > ISO OFF drops the ISO label's request on a film box (submon.c): stock's "ISO" /
    "ISO AUTO1".."AUTO3" labels are the 40x40 glyphs FIRST_ISO_LABEL..LAST_ISO_LABEL, between the boxes and whatever
    follows, so the hook takes no other element."""
    module, boxes, fw, table = generated
    first, last = submon_constant('FIRST_ISO_LABEL'), submon_constant('LAST_ISO_LABEL')
    assert (first, last) == (305, 312) and first > submon_constant('LAST_BOX')
    for glyph in range(first, last + 1):
        assert tuple(fw.u32(table + 12 * glyph, 2)) == (40, 40), glyph
    assert tuple(fw.u32(table + 12 * (last + 1), 2)) != (40, 40)
