"""The FILM ICONS options guide finds its row by the name stock draws: the row
has no icon, as no other row on SCREEN SET-UP has one."""
from importlib import import_module
import json
from pathlib import Path
import struct
from types import SimpleNamespace

import pytest

from tools.walkthroughs.target import selected

ROOT = Path(__file__).resolve().parents[4]
with selected('x70-110', ()):     # the module asks which mods the build has
    icon_packs = import_module('decomp.mods.film-sims.walkthroughs.icon_packs')
LISTS, SAMPLES = 0x1000, 0x2000


def encoded(text):
    return struct.pack(f'<{len(text) + 1}H', *(0xe100 + ord(char) for char in text), 0)


class Memory:
    """Object lists as stock keeps them: (text, kind, x, y) boxes of 100 x 30."""
    def __init__(self, objects):
        self.data = bytearray(0x20000)
        self.symbols = {'ov48b_object_lists': LISTS, 'film_icon_samples': SAMPLES}
        for index in range(3):
            struct.pack_into('<IHHII', self.data, SAMPLES + 20 * index, 0x58424d52, 36, 36, 0x3000 + index, 300)
        node, text_at = 0x4000, 0x8000
        struct.pack_into('<I', self.data, LISTS, node if objects else 0)
        for index, (text, kind, x, y) in enumerate(objects):
            address = text
            if isinstance(text, str):
                address = text_at + 0x200 * index
                self.data[address:address + 2 * len(text) + 2] = encoded(text)
            following = node + 0x100 if index + 1 < len(objects) else 0
            struct.pack_into('<6I', self.data, node, following, 1, 0xff0, address, 0, kind)
            struct.pack_into('<2H', self.data, node + 0x2a, 100, 30)
            struct.pack_into('<2h', self.data, node + 0x30, x, y)
            node += 0x100
        self.board = SimpleNamespace(read_memory=lambda at, size, core=0: bytes(self.data[at:at + size]))

    def word(self, address):
        return struct.unpack_from('<I', self.data, address)[0]


ROWS = [('FOCUS CHECK', 1, 60, 100), ('FILM ICONS', 1, 60, 148), ('TILES', 1, 500, 148)]


def check(objects):
    guide = SimpleNamespace(report={})
    icon_packs.check_row(Memory(objects), guide, 'STOCK')
    return guide.report['film_icons_row']


def test_the_row_is_found_by_its_name():
    assert check(ROWS) == dict(name=(60, 148, 160, 178), value=[(500, 148, 600, 178)])


@pytest.mark.parametrize('objects, message', (
    ([ROWS[0], ROWS[2]], 'row name'),
    (ROWS[:2], 'row value'),
    (ROWS + [(0x3001, 2, 460, 148)], 'sample drawn'),
))
def test_a_missing_name_or_value_or_a_drawn_sample_is_refused(objects, message):
    with pytest.raises(AssertionError, match=message):
        check(objects)


def test_the_x70_row_declares_no_icon():
    spec = ROOT / 'decomp/mods/lib/films/icon-choice/x70-110/assets.json'
    icons = json.loads(spec.read_text()).get('icons', {}) if spec.is_file() else {}
    assert not [name for name in icons if name.startswith('film_icons_item.')]
