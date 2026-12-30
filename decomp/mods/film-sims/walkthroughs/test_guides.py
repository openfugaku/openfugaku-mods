"""Catalog invariants and native regressions for the executable owner guides.

Run from the root: .venv/bin/python -m unittest discover -s
decomp/mods/film-sims/walkthroughs -p 'test_*.py' -v
"""
from collections import Counter
import importlib.util
import json
from pathlib import Path
import struct
from types import SimpleNamespace
import unittest


ROOT = Path(__file__).resolve().parents[4]
from fujimod.walkthroughs import discover
from tools.walkthroughs.target import selected
from tools.walkthroughs.fixtures import merged_files


def owner_guides(*names):
    from tools.walkthroughs.target import selected
    with selected('x70-110',('recipes','film-editor','card-films','menu-theme')):
        return [item for name in names
                for item in discover(ROOT/'decomp/mods'/name/'walkthroughs')]


def owner_modules():
    from tools.walkthroughs.films import catalog,observe
    return owner_guides('film-sims','card-films','film-editor'),catalog,observe


class CatalogTests(unittest.TestCase):
    def test_card_fixture_populates_every_declared_slot_with_distinct_valid_looks(self):
        _, catalog, _ = owner_modules()
        self.assertEqual(catalog.CARD_IDS, tuple(range(200, 216)))
        documents = [json.loads(data) for data in catalog.CARD_FILES.values()]
        self.assertEqual(len(documents), 16)
        self.assertEqual(len({tuple(document['chroma']) for document in documents}), 16)
        self.assertTrue(all(document['base'] == 'provia' for document in documents))
        self.assertTrue(all(len(document['name']) <= 27 for document in documents))
        self.assertTrue(all(len(data) < 4095 for data in catalog.CARD_FILES.values()))

    def test_hide_film_batches_cover_each_installed_film_once(self):
        guides=owner_guides('hide-films')
        batches=[guide.function.hidden_film_ids for guide in guides
                 if hasattr(guide.function,'hidden_film_ids')]
        ids=[ident for batch in batches for ident in batch]
        self.assertEqual(len(ids),len(set(ids)))
        self.assertEqual(set(ids),set(self.PICKER_ORDER)|set(range(200,216)))
        self.assertTrue(all(1<=len(batch)<=4 for batch in batches))

    def test_hide_film_walkthrough_identities_are_unique(self):
        from tools.walkthroughs.__main__ import execution_plan
        guides = owner_guides('hide-films')
        execution_plan([(f'hide-films/{g.source.stem}/{g.name}', g) for g in guides])

    SOURCES = 21    # stock 11, five color films, Neutral, four ACROS films
    ICON_ONLY = 1   # LEICA X artwork after the sources in film_icon_names
    BUILTIN_CARDS = 2   # FILM EDITOR source capacity after film_sources (FM_FILM_BUILT_INS)
    # lib-films/picker film_static_order: color films first, ACROS, then monochrome.
    PICKER_ORDER = (0, 3, 1, 13, 12, 11, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 7, 9, 8, 10, 5)

    def catalog_inventory(self, count):
        _, module, _ = owner_modules()
        known = module.KNOWN_BUILTINS[:count]
        first_card = 14 + self.SOURCES - 11
        keys = tuple(film.key for film in known)+tuple(range(first_card, first_card+16))
        values = tuple(film.value for film in known)+tuple(range(200,216))
        rows = {index:dict(mod='lib-films/picker',name='film_picker' if index == 0 else f'alias_{index}',
                    static_count=11,dynamic_count=0,dynamic_key_first=0,dynamic_value_first=0,
                    keys=keys,values=values,capacity=count+16) for index in range(7)}
        order_address = 0x1000
        symbols = [dict(mod='lib-films/picker',name='film_static_order',address=hex(order_address),
                        size=4*len(self.PICKER_ORDER))]
        # The unloaded oracle copies; the icon names end with the card-film artwork.
        sections = {module.SOURCES_SECTION: bytes(self.SOURCES*116),
                    module.ICONS_SECTION: bytes((self.SOURCES+self.ICON_ONLY+1)*module.ICON_RECORD_BYTES)}
        inline = {index:dict(mod='film-editor',name=name,
                             count=self.SOURCES+self.ICON_ONLY+1 if index==4 else self.SOURCES+self.BUILTIN_CARDS)
                  for index,name in enumerate(
            ('film_tone_source','film_colour_source','film_chroma_source','film_luma_source','film_icon_choice'))}
        names=['card-films','film-editor']+(['film-sims'] if count==self.SOURCES else [])
        word = lambda address: self.PICKER_ORDER[(address - order_address) // 4]
        return module, SimpleNamespace(native_settings=rows,manifest=dict(symbols=symbols,
            availability=[dict(name=name,available=True) for name in names]),inline_choices=inline,word=word,
            sections=sections,unloaded_section=sections.__getitem__)

    def test_registered_builtin_provider_preserves_card_keys(self):
        for count in (11,self.SOURCES):
            module, inventory = self.catalog_inventory(count)
            selected = module.compiled_catalog(inventory)
            self.assertEqual(len(selected.builtins),count)
            self.assertEqual(len(selected.films),count+16)
            self.assertEqual(selected.films[count].key,24)
            self.assertEqual(selected.films[-1].value,215)
            self.assertEqual(len(selected.sources),self.SOURCES)
            self.assertEqual([film.value for film in selected.editor_sources[self.SOURCES:]],
                             [213])
            self.assertEqual(selected.editor_sources[self.SOURCES].key, 24 + 13)
            picker = [film.value for film in selected.picker]
            self.assertEqual(picker[:count], [v for v in self.PICKER_ORDER if v < 14 or count > 11])
            self.assertEqual(picker[count:], list(range(200,216)))

    def test_unknown_or_mismatched_compiled_choice_cannot_be_skipped(self):
        module, inventory = self.catalog_inventory(self.SOURCES)
        inventory.native_settings[0]['static_count'] = 18
        with self.assertRaisesRegex(AssertionError,'Unknown compiled'):
            module.compiled_catalog(inventory)
        for field, value in (('keys',(123,)),('values',(123,)),('capacity',self.SOURCES+17),('dynamic_key_first',19)):
            module, inventory = self.catalog_inventory(self.SOURCES)
            inventory.native_settings[0][field] = value
            with self.assertRaises(AssertionError):
                module.compiled_catalog(inventory)

    def test_source_or_icon_array_growth_cannot_omit_its_oracle(self):
        module, _ = self.catalog_inventory(self.SOURCES)
        for name in (module.SOURCES_SECTION, module.ICONS_SECTION):
            module, inventory = self.catalog_inventory(self.SOURCES)
            inventory.sections[name] += bytes(4)
            with self.assertRaisesRegex(AssertionError,'array differs'):
                module.compiled_catalog(inventory)

    def test_editor_branches_use_fresh_real_card_inputs_with_one_free_save_slot(self):
        guides, catalog, _ = owner_modules()
        by_name = {guide.name: guide for guide in guides}
        for name in ('save_film', 'save_as_new', 'new_film', 'discard_changes', 'keep_editing'):
            chain = []
            function = by_name[name].function
            while function:
                chain.append(function)
                function = function.walkthrough_start_from
            self.assertEqual(merged_files(chain), {**catalog.EDITOR_FILES,
                'FUJIMOD/SETTINGS.JSN': b'{"films":{"hidden":[]}}'})
        self.assertEqual(len(catalog.EDITOR_FILES), 15)
        self.assertNotIn('FUJIMOD/FILMS/215.JSN', catalog.EDITOR_FILES)

    def test_every_inline_source_and_icon_has_an_executable_branch(self):
        guides, catalog, _ = owner_modules()
        names = {guide.name for guide in guides}
        expected={f'{prefix}_{index+1:02}'
                  for prefix in ('tone_sources','color_sources','chroma_sources','luma_sources')
                  for index in range(len(catalog.KNOWN_BUILTINS)+catalog.BUILTIN_CARD_CAPACITY)}
        expected.update(f'film_icons_{index+1:02}' for index in range(len(catalog.KNOWN_BUILTINS)+1))
        self.assertTrue(expected <= names,expected-names)

    def test_every_film_option_has_a_native_commit_and_photo_outcome_branch(self):
        guides, catalog, _ = owner_modules()
        choices = [guide for guide in guides if guide.source.stem == 'film_choices']
        self.assertEqual({guide.name for guide in choices},
                         {f'film_{index+1:02}' for index in range(len(catalog.KNOWN_BUILTINS))} |
                         {f'card_films_{index+1:02}' for index in range(len(catalog.CARD_IDS))})
        for guide in choices:
            self.assertEqual(merged_files([guide.function]), {**catalog.CARD_FILES,
                    'FUJIMOD/SETTINGS.JSN': b'{"films":{"hidden":[]}}'})

    def test_x70_bracket_slots_and_custom_profile_have_sequential_option_guides(self):
        guides, catalog, _ = owner_modules()
        branches = [guide for guide in guides if guide.source.stem in ('bracketing', 'custom_profile')]
        expected={f'film_{slot}_{kind}_{index+1:02}' for slot in (1,2,3)
                  for kind,count in (('builtin',len(catalog.KNOWN_BUILTINS)),('card',len(catalog.CARD_IDS)))
                  for index in range(count)}
        expected.update(f'custom_builtin_{index+1:02}' for index in range(len(catalog.KNOWN_BUILTINS)))
        expected.update(f'custom_card_{index+1:02}' for index in range(len(catalog.CARD_IDS)))
        expected.add('bracket_ready')
        expected.update(f'recall_builtin_{index+1:02}' for index in range(len(catalog.KNOWN_BUILTINS)))
        expected.update(f'recall_card_{index+1:02}' for index in range(len(catalog.CARD_IDS)))
        expected.add('c1_ready')
        expected.add('bracket_ready')
        self.assertEqual({guide.name for guide in branches},expected)
        by_name = {guide.name: guide.function for guide in branches}
        for guide in branches:
            chain = []
            function = guide.function
            while function:
                chain.append(function)
                function = function.walkthrough_start_from
            self.assertEqual(merged_files(chain), {**catalog.CARD_FILES,
                    'FUJIMOD/SETTINGS.JSN': b'{"films":{"hidden":[]}}'})
            if guide.name.startswith('custom_'):
                self.assertIs(chain[1], by_name[guide.name.replace('custom_', 'recall_', 1)])
                self.assertIs(chain[2], by_name['c1_ready'])
            if guide.name.startswith('film_'):
                self.assertIs(chain[1], by_name['bracket_ready'])


class NativeEditorChoices(unittest.TestCase):
    """Exercise the compiled editor's actual input callbacks, with explicit
    downstream UI/REC substitutions. These are isolated state regressions;
    only the native walkthroughs can qualify published UI/outcome coverage.
    """
    @classmethod
    def setUpClass(cls):
        from decomp.mods.lib.tests import modtest
        from elftools.elf.elffile import ELFFile
        from tools.emulator.prepare.harness import FirmwareHarness
        from tools.firmware_registry import firmware_for_source
        from tools.walkthroughs.inventory import Inventory
        cls.build = modtest.runtime('film-sims')
        cls.report = ROOT/'decomp/mods/film-sims/out/tests/walkthroughs-native'
        cls.report.mkdir(parents=True, exist_ok=True)
        cls.inventory = Inventory(cls.build)
        cls.manifest = cls.inventory.manifest
        with (cls.build/'mods.elf').open('rb') as stream:
            elf = ELFFile(stream)
            symtab = elf.get_section_by_name('.symtab')
            cls.symbols = {}
            source = None
            for symbol in symtab.iter_symbols():
                if symbol['st_info']['type'] == 'STT_FILE':
                    source = symbol.name
                elif symbol.name and (symbol['st_info']['bind'] != 'STB_LOCAL' or source == 'film_editor.c'):
                    cls.symbols[symbol.name] = symbol['st_value']
            offset_symbol, = symtab.get_symbol_by_name('film_editor_sources_offset')
            offset_section = elf.get_section(offset_symbol['st_shndx'])
            cls.source_offset = struct.unpack_from('<I',offset_section.data(),
                offset_symbol['st_value']-offset_section['sh_addr'])[0]
        cls.harness = FirmwareHarness(firmware=firmware_for_source(__file__), sections=('kernel0', 'section4', 'section5'), ram_fixture=(),
            payloads=[(int(region['address'], 16), (cls.build/region['file']).read_bytes())
                      for region in cls.manifest['regions']])
        for name in ('refresh', 'x70_canvas_changed', 'x70_menu_redraw'):
            cls.harness.stub(cls.symbols[name], 0, label='Isolated editor callback downstream boundary: '+name)
        cls.results = []
        _, cls.catalog, cls.observer = owner_modules()
        cls.compiled = cls.catalog.compiled_catalog(cls.inventory)
        # The isolated callbacks need the built-in card recipes. Run their
        # boot subscriber so the real loader parses and publishes them.
        init, = (entry for entry in cls.manifest['inits']
                 if (entry['mod'], entry['name'], entry['stage']) == ('card-films', 'enroll', 'early'))
        result = cls.harness.call(int(init['address'], 16), (), max_instructions=20_000_000,
                                  record_stores=True)
        cls.results.append(dict(entry='card-films boot enrollment', result=result))
        if result['failure'] is not None or not result['returned']:
            raise AssertionError(f"Card films enrollment failed: {result['failure']}")
        cls.sources = len(cls.compiled.editor_sources)

    def test_linked_inventory_enrolls_every_native_occurrence_and_declared_card_slot(self):
        inventory = self.inventory
        from tools.walkthroughs.films.catalog import BUILTIN_CARD_CAPACITY
        # FILM EDITOR's source pickers hold every built-in card slot, filled or not.
        capacity = len(self.compiled.sources) + BUILTIN_CARD_CAPACITY
        raw = [row for row in inventory.native_settings.values() if row['mod'] == 'lib-films/picker']
        self.assertEqual(len(raw), 7)
        self.assertTrue(all(row['capacity'] == len(self.compiled.films) for row in raw))
        self.assertEqual(len({row['canonical'] for row in raw}), 5)
        options = Counter(entry[0] for entry in inventory.option_requirements
                          if entry[0].startswith(('lib-films/', 'film-editor/')))
        expected = {
            f'lib-films/{picker}': len(self.compiled.films)
            for picker in ('film_picker', 'film_custom_picker', 'film_bracket_1_picker',
                           'film_bracket_2_picker', 'film_bracket_3_picker',
                           'raw-conversion/film_raw_conversion_picker')
        }
        expected.update({f'film-editor/film_{name}_source': capacity
                         for name in ('chroma', 'luma', 'colour', 'tone')})
        expected.update({
            'film-editor/film_icon_choice': len(self.compiled.icons) + 1,
            'lib-films/icon-choice/x70-110/film_icons_item': 3,
            'film-editor/fm_feature_row_100': 2,
        })
        self.assertEqual(options, expected)
        self.assertEqual(sorted(row['count'] for row in inventory.inline_choices.values()), sorted([capacity]*4+[len(self.compiled.icons)+1]))
        self.assertEqual({entry[2] for entry in inventory.screen_requirements
                          if entry[:2] == ('canvas', 'film-editor/film_editor_item')}, set(range(1,8)))

    def test_unlinked_bkt2_picker_descriptors_remain_stock(self):
        # Stock root 0x2c (DRIVE DIAL SETTING) has no incoming menu row.
        # Its BKT2 subtree is not the X70 shooting menu's Film BKT entry.
        from emulator.viewer.camera_catalog import CameraCatalog
        from emulator.viewer.catalog_resources import stock
        from emulator.viewer.stock_menu import StockMenus
        catalog = CameraCatalog.load('x70-110')
        image, symbols, _ = stock(catalog)
        menus = StockMenus(image, symbols, catalog)
        self.assertEqual(menus.incoming[menus.pointer(0x2c)], [])
        self.assertEqual(menus.row(symbols['ui_shooting_menu_node'], 0x1a)['child'], 0xa97b28)
        patched = {int(word['address'], 16) for word in self.manifest['words']}
        for pointer in (0xa9439c, 0xa9fff8, 0xa7de34):
            self.assertEqual(menus.nodes[pointer]['parent'], 0xa9fb88)
            self.assertTrue({pointer+0x18, pointer+0x1c}.isdisjoint(patched))

    @classmethod
    def tearDownClass(cls):
        (cls.report/'native-source-choice-results.json').write_text(json.dumps(cls.results, indent=2)+'\n')

    def call(self, name, args):
        result = self.harness.call(self.symbols[name], args, max_instructions=200_000,
                                   record_stores=True)
        self.results.append(dict(entry=name, args=args, result=result))
        self.assertIsNone(result['failure'], result)
        self.assertTrue(result['returned'], result)
        return result['return_value']

    def poke(self, destination, value):
        source = self.harness.alloc(len(value))
        self.harness.write(source, value)
        result = self.harness.call(0x4352c, (destination, source, len(value)),
                                   max_instructions=200_000, record_stores=True)
        self.results.append(dict(entry='stock memcpy: isolated editor-state setup', result=result))
        self.assertIsNone(result['failure'], result)
        self.assertTrue(result['returned'], result)

    def reset(self):
        base = self.symbols['film_editor']
        self.poke(base, struct.pack('<7i', 1, 0, 0, 0, 0, 0, 0))
        self.poke(base + 28, struct.pack('<I', 200))
        self.poke(base + 32, self.harness.read(self.symbols['film_sources'], 116))
        self.poke(base + self.source_offset, bytes(16))
        return base

    def source_recipe(self, index):
        """film_sources, then the registered built-in card films (FM_filmBuiltIns)."""
        count = len(self.compiled.sources)
        if index < count:
            return self.harness.read(self.symbols['film_sources']+116*index, 116)
        user = next(symbol for symbol in self.manifest['symbols'] if symbol['name'] == 'film_users')
        size = (user['size'] - 8) // 16
        return self.harness.read(self.symbols['FM_filmBuiltIns'] + 4 + size*(index-count) + 4, 116)

    def test_builtin_card_film_is_the_last_source(self):
        self.assertEqual(self.sources, 22)
        self.assertEqual(struct.unpack('<I', self.harness.read(self.symbols['FM_filmBuiltIns'], 4))[0], 1)
        for group in range(4):
            base = self.reset()
            for _ in range(len(self.compiled.sources) - 1):   # reset() selects source 0
                self.call('home_inline', (group, 5, 0, 0))
            for index in range(len(self.compiled.sources), self.sources):
                self.call('home_inline', (group, 5, 0, 0))
                observed = struct.unpack('<4i', self.harness.read(base+self.source_offset, 16))[group]
                self.assertEqual(observed, index)
                value = self.observer.recipe(self.harness.read(base+32, 116))
                self.assertTrue(self.observer.equal_group(value, self.observer.recipe(self.source_recipe(index)), group))

    def text(self, pointer):
        return self.harness.read(pointer, 32).split(b'\0', 1)[0].decode('ascii')

    def test_all_declared_card_documents_are_accepted_by_the_actual_film_parser(self):
        user = next(symbol for symbol in self.manifest['symbols'] if symbol['name'] == 'film_users')
        size = (user['size'] - 8) // 16
        for path, data in self.catalog.CARD_FILES.items():
            film = self.harness.alloc(size)
            self.harness.write(film, bytes(size))
            self.harness.write(film, struct.pack('<I', int(Path(path).stem)))
            self.harness.write(film + 406, Path(path).name.encode('ascii') + b'\0')
            source = self.harness.alloc(len(data)+1)
            self.harness.write(source, data + b'\0')
            self.assertEqual(self.call('FM_FilmDocument_parse', (film, source, len(data))), 0, path)
            expected = json.loads(data)
            value = self.observer.recipe(self.harness.read(film+4, 116))
            self.assertEqual(value['chroma'], expected['chroma'])
            self.assertEqual(value['gain_source'], 0)
            self.assertEqual(self.text(film+378), expected['name'])

    def test_every_source_is_reachable_in_both_directions_even_when_recipes_alias(self):
        for group in range(4):
            for key, direction in ((5, 1), (4, -1)):
                base = self.reset()
                for step in range(1, self.sources+1):
                    self.call('home_inline', (group, key, 0, 0))
                    observed = struct.unpack('<4i', self.harness.read(base+self.source_offset, 16))
                    target = step * direction % self.sources
                    self.assertEqual(observed[group], target, (group, key, step, observed))
                    value = self.observer.recipe(self.harness.read(base+32, 116))
                    source = self.observer.recipe(self.source_recipe(target))
                    self.assertTrue(self.observer.equal_group(value, source, group), (group, target))

    def test_default_hidden_films_remain_sources(self):
        # HIDE FILMS hides MONOCHROME (+Ye/R/G) and SEPIA by default; they only
        # leave the pickers. The editor still copies their groups.
        bits = self.symbols['FM_Films_list']
        saved = self.harness.read(bits, 4)
        self.poke(bits, struct.pack('<I', sum(1 << i for i in (7, 9, 8, 10, 5))))
        try:
            for group in range(4):
                base = self.reset()
                seen = []
                for _ in range(self.sources):
                    self.call('home_inline', (group, 5, 0, 0))
                    seen.append(struct.unpack('<4i', self.harness.read(base+self.source_offset, 16))[group])
                self.assertEqual(seen, [(i+1) % self.sources for i in range(self.sources)], group)
        finally:
            self.poke(bits, saved)

    def test_fine_adjustment_invalidates_only_its_source_label(self):
        for group in range(4):
            base = self.reset()
            self.poke(base, struct.pack('<2i', 2+group, 0))
            self.call('panel_input', (5, 0, 0))
            observed = struct.unpack('<4i', self.harness.read(base+self.source_offset, 16))
            self.assertEqual(observed, tuple(-1 if index == group else 0 for index in range(4)))
