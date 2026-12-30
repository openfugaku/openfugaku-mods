"""The saved-layout guide judges every LCD frame after power on, REC's first included."""
from contextlib import nullcontext
from importlib import import_module
from types import SimpleNamespace

import numpy as np
import pytest

layout = import_module('decomp.mods.hud-layout.walkthroughs.layout')
STEP_TICKS = 100_000
REC = 5
STOCK_BOXES = dict(battery=layout.STOCK_BATTERY)


class Board:
    """Shows the battery in the box `shown(step)` names after each run."""

    def __init__(self, shown):
        self.shown, self.step, self._run_observers = shown, 0, []

    @property
    def virtual_ticks(self):
        return self.step * STEP_TICKS

    def run(self):
        self.step += 1
        for observe in tuple(self._run_observers):
            observe()

    def read_memory(self, address, size, core):
        return bytes(size)

    def scanout(self, instance, *, png):
        boxes = self.shown(self.step)
        if boxes is None:
            return None
        rgb = np.zeros((480, 720, 3), np.uint8)
        x0, y0, x1, y1 = boxes['battery']
        rgb[y0 + 2:y1 - 2, x0 + 2:x1 - 2] = 255
        return SimpleNamespace(rgb=rgb, state={})


def run_guide(shown):
    board = Board(shown)

    def power_cycle(*, on_progress):
        while board.step < REC:
            on_progress(board)
            board.run()
        board.run()  # the camera's own waits after REC

    def wait_until(predicate, description, **limits):
        while not predicate():
            board.run()

    camera = SimpleNamespace(
        board=board, power_cycle=power_cycle, wait_until=wait_until, symbols={'ui_input_settings': 0},
        catalog=SimpleNamespace(entry={'id': 'x70-110'}),
        osd_memory=SimpleNamespace(layout=SimpleNamespace(lcd_selector=0)),
        word=lambda name: layout.STOCK if name == 'hud_layout_phone' else layout.STANDARD)
    guide = SimpleNamespace(fixture=lambda title: nullcontext(), step=lambda title: nullcontext())
    layout.boot_saved_layout(camera, guide)
    return board


def test_saved_layout_from_the_first_frame_passes():
    board = run_guide(lambda step: STOCK_BOXES if step >= REC else None)
    assert not board._run_observers


@pytest.mark.parametrize('wrong', [2, REC, REC + 1, REC + 2])
def test_one_frame_in_the_other_layout_fails(wrong):
    """Before REC, in the step that reaches it, right after it, and later."""
    with pytest.raises(AssertionError, match='PHONE'):
        run_guide(lambda step: layout.PHONE_BOXES if step == wrong else
                  STOCK_BOXES if step > wrong else None)
