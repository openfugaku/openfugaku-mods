"""Action accessors match native popup captions and Q choice artwork."""
from pathlib import Path
import unittest
from elftools.elf.elffile import ELFFile

ROOT = Path(__file__).resolve().parents[5]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture
from tools.walkthroughs.inventory import Inventory

LIB = ROOT / 'decomp/mods/lib/bindings'
FIXTURE = LIB / 'tests/action-presentation-fixture'
ENROLLING = {'lib-resources/qfn-stock-menu', 'lib-menu-shooting', 'lib-shape-state',
             'aspect-ratio', 'surround-view', 'snap-focus'}



class ActionPresentationTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(FIXTURE)
        cls.inventory = Inventory(cls.build)
        with (cls.build / 'mods.elf').open('rb') as stream:
            elf_symbols = {symbol.name: symbol['st_value']
                           for symbol in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()
                           if symbol.name}
        cls.symbols = {**cls.inventory.camera_catalog.stock_symbols(), **elf_symbols}

    def setUp(self):
        self.fixture = NativeFixture(self.build, extra_sections=('overlay4a', 'overlay4b'),
                                     max_instructions=100_000_000)
        # FM_BootBackground (stage overlays) enrolls the stock Q/Fn catalog,
        # builds the shooting menu, then enrolls the mods' actions on it. The
        # fixture has no storage boot, settings timer or binding runtime, so
        # only these subscribers run, in boot order.
        for init in self.fixture.manifest['inits']:
            if init['stage'] == 'overlays' and init['mod'] in ENROLLING:
                self.fixture.call(int(init['address'], 16), max_instructions=100_000_000)

    def call(self, name, *args):
        return self.fixture.call(self.symbols[name], args)

    def word(self, address):
        return self.fixture.get(address)

    def c_string(self, address, limit=512):
        return self.fixture.h.read(address, limit).split(b'\0', 1)[0].decode('utf-8')

    def valid_artwork(self, artwork):
        if 0xe000 <= artwork <= 0xf8ff or artwork & 0xffff0000 == 0xff000000:
            return artwork
        return artwork if artwork and self.call('x70_bitmap_resource', artwork) else 0

    def resource_caption(self, resource):
        if not resource:
            return ''
        custom = self.call('x70_text_view', resource, self.fixture.h.alloc(40))
        if custom:
            text = self.word(custom + 4)
            text_fn = self.word(custom + 8)
            if not text and text_fn:
                text = self.fixture.call(text_fn, (custom,))
            value = self.c_string(text) if text else ''
            if value and 0xe000 <= ord(value[0]) <= 0xf8ff:
                value = value[1:]
            return value
        wide = self.fixture.call(self.symbols['ov48b_resource_text'], (resource, 0))
        if not wide:
            return ''
        data = self.fixture.h.read(wide, 256)
        units = []
        for index in range(0, len(data), 2):
            code = int.from_bytes(data[index:index + 2], 'little')
            if not code:
                break
            units.append(code)
        if units and 0xe000 <= units[0] <= 0xf8ff and not 0xe100 <= units[0] <= 0xe1ff:
            units.pop(0)
        return ''.join(chr(code - 0xe100 if 0xe100 <= code <= 0xe1ff else code)
                       for code in units)

    def resource_artwork(self, resource):
        if self.valid_artwork(resource):
            return resource
        custom = self.call('x70_text_view', resource, self.fixture.h.alloc(40)) if resource else 0
        if custom:
            artwork = self.word(custom + 12)
            if self.valid_artwork(artwork):
                return artwork
            text = self.word(custom + 4)
            text_fn = self.word(custom + 8)
            if not text and text_fn:
                text = self.fixture.call(text_fn, (custom,))
            value = self.c_string(text) if text else ''
            glyph = ord(value[0]) if value else 0
            return glyph if 0xe000 <= glyph <= 0xf8ff and not 0xe100 <= glyph <= 0xe1ff else 0
        wide = self.fixture.call(self.symbols['ov48b_resource_text'], (resource, 0))
        if not wide:
            return 0
        code = self.fixture.h.read(wide, 2)
        artwork = int.from_bytes(code, 'little')
        return artwork if 0xe000 <= artwork <= 0xf8ff and not 0xe100 <= artwork <= 0xe1ff else 0

    def test_stock_and_mod_action_values_match_native_popup(self):
        from decomp.mods.lib.bindings.gen_catalog import stock_actions

        stock = stock_actions('x70-110')
        stock_names = {action['id'] for action in stock}
        expected_counts = {action['id']: len(action['values']) for action in stock
                           if action.get('source') != 'menu'}
        names = [*stock_names, 'aspect_ratio', 'surround_view', 'select_recipe', 'snap_focus',
                 'snap_focus_distance']
        self.assertEqual(self.word(self.symbols['qfn_stock_status']), 0)
        for name in names:
            with self.subTest(action=name):
                action_name = self.fixture.h.alloc(len(name) + 1, data=name.encode() + b'\0')
                action = self.call('x70_qfn_binding_named', action_name)
                self.assertNotEqual(action, 0, f'{name} was not enrolled')
                count = self.call('action_count', action)
                if name in expected_counts:
                    self.assertGreaterEqual(count, expected_counts[name])  # other mods in the shared build may add values
                elif name in stock_names:
                    self.assertEqual(count, self.call('bindings_presentation_popup_count', action))
                popup_id = self.call('bindings_presentation_popup_id', action)
                if not count:
                    self.assertEqual(self.call('action_current', action), 0xffffffff)
                    self.assertEqual(popup_id, 0)
                    continue

                self.assertNotEqual(popup_id, 0, f'{name} has no native popup')
                popup_current = self.call('x70_mod_setting_current', popup_id)
                self.assertEqual(self.call('action_current', action),
                                 0xffffffff if popup_current == 0x7ffffffe else popup_current)
                for index in range(count):
                    key = self.call('action_key', action, index)
                    with self.subTest(action=name, option=index, key=key):
                        self.assertEqual(self.call('bindings_presentation_popup_key', action, index), key)
                        caption_resource = self.call('bindings_presentation_popup_resource', action, index, 1)
                        art_resources = [self.call('bindings_presentation_choice_resource', action, key, word)
                                         for word in (0, 1)]
                        expected_caption = self.resource_caption(caption_resource)
                        caption = self.fixture.h.alloc(385)
                        self.call('action_caption', action, key, caption, 385)
                        actual_caption = self.c_string(caption, 385)
                        self.assertEqual(actual_caption, expected_caption)
                        expected_artwork = next((artwork for artwork in
                            (self.resource_artwork(resource) for resource in art_resources) if artwork), 0)
                        self.assertEqual(self.call('action_artwork', action, key), expected_artwork)


if __name__ == '__main__':
    unittest.main()
