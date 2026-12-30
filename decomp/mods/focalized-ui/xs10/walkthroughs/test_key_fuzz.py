"""The X-S10's random keys never confirm a save or start a long operation, whatever the seed."""
from types import SimpleNamespace

import pytest

from . import key_fuzz

IQ, TAB, FORMAT, BASE = 0x153dc78, 0x15581b0, 0x2000000, 0x2000100
CUSTOM = int(key_fuzz.ways.target()['symbols']['custom_menu_table'], 0)
CUSTOM_PAGE, CUSTOM_LIST, CONFIRM = 0x2000200, 0x2000300, 0x2000400
ABOVE = {IQ: TAB, TAB: 0, CUSTOM: IQ, CUSTOM_PAGE: CUSTOM, CUSTOM_LIST: CUSTOM_PAGE, BASE: TAB, FORMAT: BASE, CONFIRM: FORMAT}
ROWS = {IQ: [(0x89, CUSTOM), (0x35, 0x2000500)], BASE: [(0xac, FORMAT), (0x99, 0x2000600)], FORMAT: [(0, CONFIRM)]}


class Camera:
    """The camera's own menu on one row: the menu's words and the keys sent."""

    def __init__(self, table, row=0):
        self.table, self.row, self.sent = table, row, []

    def page_kind(self):
        return None

    def menu_open(self):
        return 1

    def cursor_row(self):
        return self.row

    def u32(self, address):
        return ABOVE.get(address - 16, 0)

    def press(self, control, until=None, description=None):
        self.sent.append(control)


@pytest.fixture(autouse=True)
def menu(monkeypatch):
    monkeypatch.setattr(key_fuzz, 'nav', SimpleNamespace(page_open=lambda camera: False))
    monkeypatch.setattr(key_fuzz.ways, 'node', lambda camera: camera.table)
    monkeypatch.setattr(key_fuzz.ways, 'rows', lambda camera, table: ROWS.get(table, []))
    monkeypatch.setattr(key_fuzz.ways, 'declared', lambda camera, key: None)
    monkeypatch.setattr(key_fuzz, 'stock_names', lambda: {FORMAT: 'SETUP_FORMAT_TBL', BASE: 'SETUP_BASE_TBL'})


def sent(table, key, row=0):
    camera = Camera(table, row)
    key_fuzz.Session(camera).send(key, 'menu')
    return camera.sent


@pytest.mark.parametrize('key', ['ok', 'right'])
def test_custom_settings_are_entered_and_never_confirmed(key):
    assert sent(IQ, key) == [key_fuzz.CONTROLS[key]]
    for table in (CUSTOM, CUSTOM_PAGE, CUSTOM_LIST):
        for row in range(8):
            assert sent(table, key, row) == ['back']


@pytest.mark.parametrize('key', ['ok', 'right'])
def test_a_long_operation_is_not_opened(key):
    assert sent(BASE, key, 0) == ['back'] and sent(FORMAT, key) == ['back'] and sent(CONFIRM, key) == ['back']
    assert sent(BASE, key, 1) == [key_fuzz.CONTROLS[key]]


def test_every_key_of_the_alphabet_has_a_control():
    assert {key for key, _ in key_fuzz.ALPHABET} == set(key_fuzz.CONTROLS) | {'half'}


def test_every_seed_is_its_own_guide():
    for start, seeds in key_fuzz.SEEDS.items():
        for seed in seeds:
            assert getattr(key_fuzz, f'{start}_seed_{seed}').walkthrough_factory


YELLOW, GREEN, BLUE, WHITE, DARK, GREY = (235, 236, 19), (18, 233, 19), (18, 15, 234), (235,) * 3, (12,) * 3, (128,) * 3


@pytest.mark.parametrize('colours, shown', [
    ((YELLOW, GREEN, BLUE), True),
    ((WHITE, GREEN, BLUE), True),       # the marker that moves over the bars
    ((YELLOW, GREEN, WHITE), True),
    ((DARK, GREEN, BLUE), False),
    ((WHITE, WHITE, BLUE), False),
    ((DARK, DARK, DARK), False),        # a page, or stock's information display
    ((GREY, GREY, GREY), False),
])
def test_the_scene_is_told_from_a_page(colours, shown):
    places = dict(zip(key_fuzz.ways.PLACES_OF_SCENE, colours))
    assert key_fuzz.ways.shooting_screen(lambda x, y: places[x, y]) is shown
