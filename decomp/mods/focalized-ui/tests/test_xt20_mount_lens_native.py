"""MOUNT ADAPTOR SETTING on the X-T20: the lens list puts the highlighted lens in use, shows each
lens's focal length, and FOCAL LENGTH SETTING writes the lens it was opened from.

Set FOCALIZED_REVIEW_OUTPUT to a folder to keep a screenshot of each step."""
import os
from pathlib import Path

import pytest

from decomp.mods.focalized_ui.tests.test_xt20_iso_list_native import (  # noqa: F401 - fixtures
    prebuilt_iso_menu, prebuilt_iso_shooting, state)
from tools.focalized_ui.observation import read_observation

LENS_TABLE, LENS_PAGE, DIGITS_TABLE = 226, 305, 413
LENS_5, LENS_6 = 4, 5
SHOOTING_MENU = 0xea3b38    # X-T20 2.11's SHOOTING MENU table (id 48)
pytestmark = [pytest.mark.slow, pytest.mark.timeout(900),
              pytest.mark.focalized_ui_cpu_seconds(600)]


class Lenses:
    def __init__(self, menu):
        self.menu, self.camera, self.shots = menu, menu.camera, 0

    def seen(self):
        return read_observation(self.camera.board, self.menu.symbols, complete=False)

    def shown(self):
        seen = self.seen()
        return tuple(bytes(text.utf8).split(b'\0')[0].decode() for text in (seen.focused_label, seen.focused_value))

    def settle(self):
        """Wait for the drawn row: a moving list publishes no text and takes no OK."""
        self.menu.until(lambda: self.shown()[0])
        self.camera.run(100_000_000)

    def shot(self, name):
        folder = os.environ.get('FOCALIZED_REVIEW_OUTPUT')
        self.camera.run(320_000_000)
        if folder:
            Path(folder).mkdir(parents=True, exist_ok=True)
            self.shots += 1
            self.camera.save(Path(folder) / f'{self.shots:02}-{name}.png')

    def key(self, name, after=60_000_000):
        self.menu.press(name, after=after)
        self.camera.run(80_000_000)

    def child_row(self, table, wanted):
        """The raw row of the stock table at `table` that opens table `wanted`."""
        rows = self.camera.word(table + 16)
        for raw in range(64):
            if self.camera.word(rows + raw * 8) == 0x7ffffffe:
                break
            child = self.camera.word(rows + raw * 8 + 4)
            if child and self.camera.word(child + 24) == wanted:
                return raw
        pytest.fail(f'table {wanted} is not under {table:#x}')

    def lens_page(self):
        """The one page every lens opens."""
        lenses = self.camera.word(self.camera.word(SHOOTING_MENU + 16) + 8 * self.child_row(SHOOTING_MENU, LENS_TABLE) + 4)
        return self.camera.word(self.camera.word(lenses + 16) + 4)

    def cursor(self, raw):
        for _ in range(12):
            now = state(self.menu)['raw_row']
            if now == raw:
                self.settle()
                return
            self.key('DOWN' if now < raw else 'UP')
        pytest.fail(f'raw row {raw} not reached: {state(self.menu)}')

    def open(self, table):
        self.key('EXE_M')
        self.menu.until(lambda: state(self.menu)['child_key'] == table)
        self.settle()

    def back_to_list(self):
        self.key('DISP_B')
        self.menu.until(lambda: state(self.menu)['child_key'] == LENS_TABLE)
        self.settle()

    def open_list(self):
        self.menu.goto_tab(2)
        self.menu.select(self.child_row(SHOOTING_MENU, LENS_TABLE))
        self.settle()
        self.open(LENS_TABLE)

    def values(self):
        """The focal length the list shows for each of the six lenses."""
        found = []
        for raw in range(6):
            self.cursor(raw)
            found.append(self.shown()[1])
        return found

    def open_editor(self):
        self.open(LENS_PAGE)
        self.menu.select(self.child_row(self.lens_page(), DIGITS_TABLE))
        self.key('EXE_M')
        self.menu.until(lambda: self.seen().editor)
        self.camera.run(200_000_000)

    def digits(self):
        return tuple(self.seen().editor_values[:3])

    def stage(self, wanted):
        for field, value in enumerate(wanted):
            for _ in range(4):
                if self.seen().editor_field == field:
                    break
                self.key('RIGHT')
            assert self.seen().editor_field == field
            for _ in range(12):
                now = self.digits()[field]
                if now == value:
                    break
                self.key('UP' if now < value else 'DOWN')
        assert self.digits() == tuple(wanted)


@pytest.fixture
def lenses(prebuilt_iso_menu):  # noqa: F811
    current = Lenses(prebuilt_iso_menu)
    current.open_list()
    return current


def test_lens_5_takes_a_new_focal_length_and_lens_6_keeps_its_own(lenses):
    before = lenses.values()
    print('lens list', before)
    assert all(value.endswith('mm') for value in before), before
    lenses.cursor(LENS_5)
    lenses.shot('list-before')

    old = int(before[LENS_5][:-2])
    new = 135 if old != 135 else 90
    lenses.open_editor()
    assert lenses.digits() == (old // 100, old // 10 % 10, old % 10)
    lenses.shot('editor-before')
    lenses.stage((new // 100, new // 10 % 10, new % 10))
    lenses.shot('editor-new')
    lenses.key('EXE_M')
    lenses.menu.until(lambda: not lenses.seen().editor)
    lenses.shot('lens-page')

    lenses.back_to_list()
    lenses.shot('list-after')
    # BACK from the page returns to the lens that was opened.
    assert state(lenses.menu)['raw_row'] == LENS_5
    after = lenses.values()
    print('after LENS 5', after)
    assert after == [*before[:LENS_5], f'{new}mm', before[LENS_6]]


def test_cancel_writes_nothing_and_000_is_refused(lenses):
    lenses.cursor(LENS_6)
    before = lenses.shown()
    lenses.open_editor()
    lenses.stage((0, 0, 1))
    lenses.key('DOWN')
    assert lenses.digits() != (0, 0, 0)
    lenses.key('DISP_B')
    lenses.menu.until(lambda: not lenses.seen().editor)
    lenses.back_to_list()
    assert lenses.shown() == before


def test_back_keeps_the_highlighted_lens(lenses):
    opened = state(lenses.menu)['raw_row']
    chosen = LENS_6 if opened != LENS_6 else LENS_5
    lenses.cursor(chosen)
    label = lenses.shown()[0]
    lenses.key('DISP_B', after=200_000_000)
    lenses.menu.until(lambda: state(lenses.menu)['child_key'] == 0)
    lenses.shot('shooting-page')
    lenses.settle()
    lenses.open(LENS_TABLE)
    assert state(lenses.menu)['raw_row'] == chosen
    assert lenses.shown()[0] == label
