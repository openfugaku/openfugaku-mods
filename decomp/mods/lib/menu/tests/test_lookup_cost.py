"""Bound both declaration and active-node queries over every registered probe item."""
import json
import struct
import unittest
from . import test_shared_pages as shared


class LookupCostTests(unittest.TestCase):
    setUpClass = classmethod(shared.SharedPagesTests.setUpClass.__func__)
    setUp = shared.SharedPagesTests.setUp
    call = shared.SharedPagesTests.call
    put = shared.SharedPagesTests.put
    get = shared.SharedPagesTests.get
    var = shared.SharedPagesTests.var
    init = shared.SharedPagesTests.init

    def test_indices_are_bounded_for_every_registered_owner_and_stock_node(self):
        self.init()
        count = self.var('x70_menu_item_count')
        declared = json.loads((self.build/'menu-manifest.json').read_text())['items']
        fixture_items = {item['address'] for item in declared if item['mod'] == 'menu-shared-card-probe'}
        self.assertTrue(fixture_items)
        items = struct.unpack('<'+str(count)+'I', self.h.read(self.symbols['x70_menu_items'], count*4))
        self.assertCountEqual([item for item in items if item in fixture_items], fixture_items)
        for index, item in enumerate(items):
            result = self.h.call(self.symbols['x70_menu_internal_item_index'], (item,), max_instructions=80)
            self.assertTrue(result['returned'], result['failure'])
            self.assertEqual(result['return_value'], index)
        for node in (0, 0xa80174, 0xa9cc2c):
            self.put(0xc90900, node)
            self.put(0xc91c68, 1)
            result = self.h.call(self.symbols['x70_menu_internal_active_item'], max_instructions=80)
            self.assertTrue(result['returned'], result['failure'])
            self.assertEqual(result['return_value'], 0)
