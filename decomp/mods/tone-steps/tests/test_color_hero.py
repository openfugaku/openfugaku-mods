"""COLOR hero authoring contracts, not native execution evidence."""
from contextlib import contextmanager
from pathlib import Path
import struct
from types import SimpleNamespace

import pytest

from fujimod.walkthroughs import discover
from tools.walkthroughs import docs
from tools.walkthroughs.target import selected


MOD = Path(__file__).resolve().parents[1]
KEYS = (6, 7, 0, 1, 2, 3, 4, 8, 9)
VALUES = (4, 3, 2, 1, 0, -1, -2, -3, -4)
CARD = ('stock', 'ui_shooting_menu_node', 0x3)


def registered():
    with selected('x70-110', ('tone-steps',)):
        return next(item for item in discover(MOD/'walkthroughs')
                    if item.source.stem == 'extended' and item.name == 'color')


def test_color_hero_binds_the_actual_documented_color_card():
    hero = registered()
    _, cards = docs.check(docs.read(['tone-steps']), {}, target='x70-110')
    assert len(cards) == 1
    assert cards[0]['ref'] == CARD
    assert cards[0]['manual'] == 'menu_shooting/color'
    assert hero.role == 'hero'
    assert hero.feature == 'tone_steps'
    assert [docs.hero_target(target) for target in hero.hero] == [(CARD, None)]
    identity = 'tone-steps/extended/color'
    docs.check_heroes(cards, {identity: hero.hero})
    assert cards[0]['hero'] == identity
    assert hero.start_from.__name__ == 'color_ready'


class ColorCamera:
    """Only authoring inputs/readbacks; never a simulated native pass."""
    playback_ui_mode = 8

    def __init__(self, guide, *, bad_latch=False):
        self.guide = guide
        self.symbols = dict(tone_steps_live_keys=0x100,
                            ui_input_settings=0x1000, tone_steps_pass=0x2000)
        self.catalog = SimpleNamespace(entry=dict(id='x70-110'))
        self.board = SimpleNamespace(read_memory=self.read_memory)
        self.session = SimpleNamespace(state_reader=lambda board: {})
        self.key = self.pending = 2
        self.opened = self.playing = False
        self.bad_latch = bad_latch
        self.committed = []
        self.verified = []
        self.photos = []
        self.playbacks = []
        self.size = None
        self.prepared = False
        self.kept = []

    def select_menu_item(self, item):
        assert docs.hero_target(item) == (CARD, None)

    def open_menu_item(self, item):
        self.select_menu_item(item)
        self.opened = True
        self.pending = self.key

    def menu(self):
        assert self.opened
        return dict(raw_items=[dict(value=key) for key in KEYS],
                    selected_item=dict(value=self.pending))

    def until(self, direction, predicate, limit):
        assert direction in ('up', 'down')
        for _ in range(limit):
            if predicate(self.menu()):
                return
            self.pending = KEYS[(KEYS.index(self.pending)
                                 + (1 if direction == 'down' else -1)) % len(KEYS)]
        raise AssertionError('Choice was not reached')

    def press(self, name):
        assert name == 'menu' and self.opened
        self.key = self.pending
        self.committed.append(self.key)
        self.opened = False

    def word(self, address):
        if address == self.symbols['tone_steps_live_keys'] + 8:
            return self.key
        assert address == self.symbols['ui_input_settings'] + 0x94
        return {0: 2, 1: 3, 2: 0, 3: 5, 4: 4}[self.key]

    def return_to_shooting(self):
        assert not self.opened and not self.playing

    def prepare_still_capture(self):
        assert self.size == 2
        self.prepared = True

    def take_photo(self):
        assert self.prepared
        self.photos.append(VALUES[KEYS.index(self.key)])
        self.guide.report.setdefault('capture_still_registers', []).append(
            [{hex(0xfff44104): 1}])
        return len(self.photos)

    def read_memory(self, address, size, core):
        assert (address, size, core) == (0x2000, 12, 0)
        value = VALUES[KEYS.index(self.key)]
        latch = value if abs(value) > 2 else 0
        return struct.pack('<3i', 0, 0, 99 if self.bad_latch else latch)

    def enter_playback(self, photo):
        assert photo == len(self.photos)
        self.playbacks.append(photo)
        self.playing = True

    def check(self, state):
        assert self.playing
        return dict(ui=dict(mode=self.playback_ui_mode))

    def half_press_shutter(self):
        self.playing = False

    def verify_option(self, owner, index, verify):
        assert owner == 'color_menu'
        assert self.committed[-1] == KEYS[index]
        verify(self, self.guide)
        self.verified.append(index)


def authored_guide():
    result = SimpleNamespace(report={}, titles=[])

    @contextmanager
    def step(title):
        yield
        result.titles.append(title)

    result.step = step
    return result


@pytest.fixture
def color_hero(monkeypatch):
    run = registered().function

    def choose_size(camera, guide, size):
        assert guide is camera.guide
        camera.size = size

    def keep_photo(camera, photo, label):
        camera.kept.append((photo, label))

    monkeypatch.setitem(run.__globals__, 'choose_size', choose_size)
    monkeypatch.setitem(run.__globals__, 'keep_photo', keep_photo)
    return run


def test_color_hero_applies_and_checks_all_nine_choices_with_existing_outcomes(color_hero):
    guide = authored_guide()
    camera = ColorCamera(guide)
    color_hero(camera, guide)
    assert camera.verified == list(range(9))
    assert set(camera.committed) == set(KEYS)
    assert camera.photos == list(VALUES)
    assert camera.playbacks == list(range(1, 10))
    for value in VALUES:
        assert f'COLOR {value:+g}' in guide.titles
        assert f'COLOR {value:+g} in REC' in guide.titles
    assert guide.titles.count('Save and view the tone photograph') == 9
    assert camera.kept == [(i, f'COLOR {value:+g}') for i, value in enumerate(VALUES, 1)]


def test_color_hero_rejects_an_incorrect_processing_latch(color_hero):
    guide = authored_guide()
    camera = ColorCamera(guide, bad_latch=True)
    # The existing outcome's failure diagnostic reads all three tone axes.
    camera.word = lambda address: 6
    with pytest.raises(AssertionError, match="99"):
        color_hero(camera, guide)
    assert not camera.verified
