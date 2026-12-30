"""Check guide navigation against the stock DRIVE descriptors and captions.

These graph checks do not qualify native walkthrough coverage.
"""
from contextlib import nullcontext
import sys
from pathlib import Path
from types import SimpleNamespace
import unittest

ROOT = Path(__file__).resolve().parents[4]

from fujimod.walkthroughs import discover
from emulator.viewer.camera_catalog import CameraCatalog
from emulator.viewer.catalog_resources import stock
from emulator.viewer.stock_menu import StockMenus
from tools.walkthroughs.target import selected


class DriveSelectionTests(unittest.TestCase):
    def test_guide_selects_film_bkt_instead_of_dynamic_range_bkt(self):
        with selected('x70-110', ('recipes', 'film-editor')):
            guides = discover(Path(__file__).parent)
        module = sys.modules[next(g.function.__module__ for g in guides if g.source.stem == 'bracketing')]
        for firmware,root,clone in (('x70-110',0xa9584c,False),('x70-110',0xa9584c,True),
                                    ('xe2-411',0xaa1550,False)):
            with self.subTest(firmware=firmware,clone=clone):
                catalog = CameraCatalog.load(firmware)
                image, symbols, _ = stock(catalog)
                menus = StockMenus(image, symbols, catalog)
                class Camera:
                    def __init__(self):
                        self.index = 0
                        self.selected = None
                        self.catalog = catalog
                        self.memory = {}
                        self.clone_root = 0x4052aa5c
                        self.clone_rows = {}
                        if clone:
                            layout = menus.layout
                            fields = layout.fields
                            expected = menus.nodes[root]
                            self.memory[self.clone_root+fields['menu_id']] = expected['code']
                            self.memory[self.clone_root+fields['type_code']] = expected['kind']
                            self.memory[self.clone_root+fields['rows_per_page']] = 10
                            table = 0x4052b000
                            self.memory[self.clone_root+fields['item_array']] = table
                            for index,row in enumerate(expected['rows']):
                                child = 0x4052c000+index*0x40
                                entry = table+index*layout.row_size
                                self.memory[entry+layout.row_key] = row['key']
                                self.memory[entry+layout.row_child] = child
                                self.memory[child+fields['parent_pointer']] = self.clone_root
                                self.memory[child+fields['setting_id']] = menus.nodes[row['child']]['setting']
                                self.clone_rows[row['key']] = child
                            end = table+len(expected['rows'])*layout.row_size
                            self.memory[end+layout.row_key] = layout.sentinel
                            self.memory[end+layout.row_child] = 0

                    def _menu_references(self):
                        return SimpleNamespace(stock=menus)

                    def return_to_shooting(self):
                        pass

                    def word(self, address):
                        return self.memory.get(address, 0)

                    def menu(self):
                        row = menus.nodes[root]['rows'][self.index]
                        node = menus.nodes[row['child']]
                        pointer = self.clone_rows[row['key']] if clone else node['pointer']
                        return dict(pointer=pointer,
                                    parent_pointer=self.clone_root if clone else root,
                                    setting_id=node['setting'], selected_item=dict(value=0))

                    def press(self, key, **kwargs):
                        if key == 'down':
                            self.index = (self.index+1) % len(menus.nodes[root]['rows'])
                        if key == 'menu':
                            self.selected = menus.nodes[root]['rows'][self.index]

                    def until(self, key, predicate, limit):
                        for _ in range(limit):
                            if predicate(self.menu()):
                                return
                            self.press(key)
                        raise AssertionError('DRIVE destination missing')

                camera = Camera()
                guide = type('Guide', (), {'step': lambda self, *args: nullcontext()})()
                module._drive_bracketing(camera, guide)
                self.assertEqual(camera.selected['key'], 6)
                self.assertEqual(camera.selected['record'][1], 1603)  # H21_REC_CONT_FILM_BKT_F
                self.assertEqual(menus.nodes[camera.selected['child']]['rows'][0]['record'][1], 1604)


if __name__ == '__main__':
    unittest.main()
