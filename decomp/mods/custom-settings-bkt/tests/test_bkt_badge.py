"""The BKT SELECT row of CUSTOM SETTINGS BKT carries artwork (xpp/menu.c).

No build and no firmware execution. BKT SELECT is a stock value list: Focal's own list
draws a row's leading artwork from its *caption* word (lib/menu's xpp_menu_row_icon reads
an XPP_MENU_ICON_TEXT declaration there), and the page's value column draws the record's
value word. Both words must hold the mod's badge, or the option shows a bare caption while
its five stock peers show a badge. Word 1 is the value/badge word and word 2 the caption
word of every stock row, which this test reads from the firmware.
"""
import json
import re
from pathlib import Path

import pytest

from tools import firmware_registry as registry

MOD = Path(__file__).resolve().parents[1]
MENU = MOD / 'xpp/menu.c'
LIBRARY = MOD.parent / 'lib/drive-modes/xpp/bkt_modes.c'        # BKT SELECT and its rows
FIRMWARE = 'xt20-211'
TARGET = registry.ROOT / 'decomp/mods/targets' / f'{FIRMWARE}.json'
STOCK_ROWS = 5
RECORD = 48                   # struct xpp_stock_record: 12 words
BADGE = (150, 42)             # the stock rows' value/badge canvas
CELL = (52, 42)               # the same ink cropped to the badge cell, for a list's row icon

pytestmark = pytest.mark.skipif(not TARGET.is_file(), reason=f'needs the {FIRMWARE} target')


def block(source, start):
    """The text of the initialiser that starts at `start` in `source`, to its `}`."""
    depth = 0
    for index in range(source.index(start), len(source)):
        if source[index] == '{':
            depth += 1
        elif source[index] == '}':
            depth -= 1
            if depth == 0:
                return source[source.index(start):index + 1]
    raise AssertionError(f'{start!r} does not close')


def stock_records():
    try:
        from tools.sd_boot import xpp_mods
        base, _, _ = xpp_mods.base_image(FIRMWARE)
    except (ImportError, OSError, KeyError) as error:
        pytest.skip(str(error))
    target = {key: int(value, 16) for key, value in json.loads(TARGET.read_text())['symbols'].items()}
    import struct
    return [struct.unpack_from(f'<{RECORD // 4}I', base.data,
                               target['bkt_select_resources'] + RECORD * row)
            for row in range(STOCK_ROWS)]


def test_the_stock_rows_keep_their_artwork_and_caption_in_words_1_and_2():
    for row, record in enumerate(stock_records()):
        assert 0xff000000 <= record[1] <= 0xff000fff, ('value word', row, hex(record[1]))
        assert record[2] and not 0xff000000 <= record[2] <= 0xff000fff, ('caption word', row, hex(record[2]))


def _default_macros(source):
    return dict(re.findall(r'#ifndef\s+(\w+)\s*\n#define\s+\1\s+(-?\d+)', source))


def test_the_row_writes_its_caption_and_badge_to_those_words():
    source, library = MENU.read_text(), LIBRARY.read_text()
    defaults = _default_macros(library)
    lists = block(library, 'lists[] = {')
    raw_words = dict(re.findall(r'\.(text_word|second_word|icon_word|badge_word)\s*=\s*(-?\d+|[A-Z0-9_]+)', lists))
    words = {field: defaults.get(value, value) for field, value in raw_words.items()}
    assert words['text_word'] == '2', 'the caption word'
    assert words['badge_word'] == '1', 'the value/badge word'
    assert words['icon_word'] in ('1', '-1'), 'the row icon word'
    assert words['second_word'] == '-1', 'no second caption word over the value word'
    assert re.search(r'labels\[i\]\.badge = modes\[i\]->badge;', library)
    mode = block(source, 'mode = {')
    assert '.badge = SELECT_BADGE' in mode
    badge = re.search(r'#define SELECT_BADGE XPP_ICON_WORD\((\w+)\)', source)
    assert badge and badge.group(1) == 'custom_settings_bkt_badge', mode
    gfx = (registry.ROOT / 'decomp/mods/targets/gfx100s-213.h').read_text()
    assert re.search(r'^#define\s+XPP_BKT_SELECT_TEXT_WORD\s+3\b', gfx, re.M)
    assert re.search(r'^#define\s+XPP_BKT_SELECT_BADGE_WORD\s+\(?-1\)?', gfx, re.M)


def test_the_caption_declares_the_row_icon():
    """An icon is only drawn from a caption that declares it: the stock rows carry a
    pictogram in their captions, and the mod's caption has to name its artwork."""
    source, library = MENU.read_text(), LIBRARY.read_text()
    assert '#include "xpp_icons.h"' in source
    assert re.search(r'labels\[i\]\.text = modes\[i\]->text;', library)
    assert '.text = SELECT_TEXT' in block(source, 'mode = {')
    text = re.search(r'#define SELECT_TEXT &(\w+)\.label', source)
    assert text
    declared = re.search(
        r'XPP_MENU_ICON_TEXT\(' + text.group(1) + r',\s*"CUSTOM SETTINGS BKT",\s*XPP_ICON_WORD\((\w+)\)\)',
        source)
    assert declared, 'the caption declaration of the row'
    assert declared.group(1) == 'custom_settings_bkt_badge_cell'


def test_the_declared_icons_are_stock_sized_vectors():
    source = MENU.read_text()
    for name, art, size in (('custom_settings_bkt_badge', 'FM_SettingBracket_badge', BADGE),
                            ('custom_settings_bkt_badge_cell', 'FM_SettingBracket_badgeCell', CELL)):
        declared = re.search(rf'XPP_ICON\({name}, (\d+), (\d+), {art}\)', source)
        assert declared, name
        assert (int(declared.group(1)), int(declared.group(2))) == size, name
    manifest = json.loads((MOD / 'mod.json').read_text())
    assert 'xpp-icons' in manifest['xpp']['libs']
    assert 'setting-bracket/badge' in manifest['xpp']['libs']
