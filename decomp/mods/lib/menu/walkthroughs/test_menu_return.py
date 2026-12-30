"""Navigation checks for the parent-return matrix; no firmware execution."""
import importlib.util
from pathlib import Path
from types import SimpleNamespace
import unittest

from fujimod.walkthroughs import discover
from tools.walkthroughs.target import selected

HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location('decomp.mods.lib.menu.walkthroughs.menu_return', HERE/'menu_return.py')
module = importlib.util.module_from_spec(spec)
# The module names its stock rows from the target's own menu tables.
with selected('x70-110'):
    spec.loader.exec_module(module)


class Choice:
    def __init__(self, card):
        self.inventory = SimpleNamespace(items={1: dict(address=1, page=card)})
        self.value = 0
        self.presses = []

    def _nodes(self):
        return {1: 100}

    def menu(self):
        return dict(pointer=100, selected_item=dict(value=self.value))

    def press(self, key, **kwargs):
        self.presses.append(key)
        if key == 'down':
            self.value += 1


class ReturnNavigationTests(unittest.TestCase):
    def test_stock_popup_does_not_follow_its_selected_child(self):
        camera = Choice(False)
        module._edit(camera)
        self.assertEqual(camera.presses, ['down'])

    def test_card_opens_one_choice_before_moving(self):
        camera = Choice(True)
        module._edit(camera)
        self.assertEqual(camera.presses, ['right', 'down'])

    def test_every_entry_has_all_returns_and_themes(self):
        with selected('x70-110'):
            names = {item.name for item in discover(HERE/'menu_return.py')}
        entries = [*map(hex, module.STOCK), *('_'.join(map(hex, path)) for path in module.STOCK_SUBMENUS),
                   *module.CARDS, *module.EXTRA]
        self.assertEqual(len(names), len(entries) * (3 * 2 + 5))
        for entry in entries:
            for theme in (0, 1):
                for key in ('back', 'ok', 'menu'):
                    self.assertIn(f'{entry}_{theme}_{key}', names)
            # MENU after a half-press, in every menu theme.
            for theme in range(5):
                self.assertIn(f'{entry}_{theme}_half_press', names)


class SettleTests(unittest.TestCase):
    def test_settle_waits_one_tick_period_then_for_the_queued_frame(self):
        class Camera:
            symbols = {'ov48b_updates': 0x1000}

            def __init__(self):
                self.board = SimpleNamespace(virtual_ticks=100)
                self.busy = 1
                self.ticks = []

            def word(self, address):
                assert address == 0x1000 + module.OV48B_UPDATES_BUSY
                return self.busy

            def wait_until(self, predicate, description, *, seconds, until_tick):
                self.ticks.append(until_tick)
                assert not predicate()
                self.board.virtual_ticks = until_tick
                assert not predicate()
                self.busy = 0
                assert predicate()

        camera = Camera()
        module._settle(camera)
        self.assertEqual(camera.ticks, [100 + round(module.SETTLE_SECONDS * 12_000_000)])


if __name__ == '__main__':
    unittest.main()
