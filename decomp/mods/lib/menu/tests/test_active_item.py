"""Native active-node lookup stays linear with the complete shipped menu."""
import json
import os
from pathlib import Path
import unittest

import pytest

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture
from tools.walkthroughs.inventory import Inventory


MODS = json.loads((ROOT/'decomp/mods/fujimod.json').read_bytes())['mods']


class ActiveItemTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime('recipes')
        cls.inventory = Inventory(cls.build)

    def test_stock_and_mod_nodes_have_bounded_active_lookup(self):
        fixture = NativeFixture(self.build, extra_sections=('overlay4a', 'overlay4b'),
                                max_instructions=100_000_000)
        inventory = self.inventory
        symbols = {**inventory.camera_catalog.stock_symbols(), **inventory.symbols}
        # Menu rows are bound at screen-on and background, after the early
        # inits this isolated harness runs for the stock image.
        fixture.posts = []
        fixture.h.stub(symbols['x70_menu_post'],
                       lambda ctx: fixture.posts.append(ctx.arg(0)) or 0,
                       label='UI-task post queue: posted callbacks are run explicitly')
        bindings = {
            'x70_menu_setup_init', 'x70_menu_power_init', 'x70_menu_screen_init',
            'x70_menu_buttons_init', 'x70_menu_save_data_init', 'x70_menu_shooting_init',
        }
        for init in fixture.manifest['inits']:
            if init['stage'] in ('late', 'overlays') and (
                    init['name'] in bindings or
                    (init['mod'], init['name']) in (('lib-menu-raw-conversion', 'bind'),
                                                   ('lib-menu-movie', 'initialize'))):
                fixture.call(int(init['address'], 16), max_instructions=100_000_000)
        count = fixture.get(symbols['x70_menu_item_count'])
        self.assertGreater(count, 16, 'Exercise the complete shipped menu inventory')
        cursor = symbols['menu_cursor']
        mode = symbols['frame_policy'] + 0xce08
        active = cursor + inventory.menu['cursor_active']
        nodes = symbols['x70_menu_nodes']
        size = inventory.menu['node_size']

        def check(node, expected, *, enabled=1, ui_mode=3):
            fixture.put(cursor, node)
            fixture.put(active, enabled)
            fixture.put(mode, ui_mode)
            result = fixture.h.call(symbols['x70_menu_internal_active_item'], (),
                                    max_instructions=32 * count + 128)
            fixture.results.append(result)
            self.assertTrue(result['returned'], result['failure'])
            self.assertIsNone(result['failure'])
            self.assertEqual(result['registers']['r0'], expected)

        # A stock popup is outside the mod-node array. It must not incur a
        # nested declaration scan while stock constructs every visible row.
        check(0xa95f00, 0)
        for index in range(count):
            with self.subTest(index=index):
                binding = fixture.get(symbols['x70_menu_item_binding'] + 4 * index)
                allowed = fixture.call(symbols['x70_menu_internal_mode_allowed'], (binding,))
                item = fixture.get(symbols['x70_menu_items'] + 4 * index)
                check(nodes + size * index, item if allowed else 0)
        check(nodes, 0, enabled=0)
        check(nodes, 0, ui_mode=32)
        check(nodes + 4, 0)
        check(nodes + size * count, 0)



if __name__ == '__main__':
    unittest.main()
