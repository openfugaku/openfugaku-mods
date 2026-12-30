"""Generated film keys preserve the selected stock settings-field prefix."""
from pathlib import Path
import unittest
from unittest.mock import patch

from decomp.mods.lib.films import stock_inputs
from tools import stock_facts
from decomp.mods.lib.films.stock_inputs import (capture_film_offset, compatibility_table, native_films, native_setting,
                                                record_words, selected_stock, store_fields, StockInputError)

Q_PICKER = ('ui_film_picker_3_children', 'ui_film_picker_3_records')
X20_VALUES = [0, 3, 1, 6, 5, 11, 9, 8, 10, 12]


class FilmInputs(unittest.TestCase):
    def test_editor_native_selection_constants_follow_the_checked_body(self):
        import importlib.util
        import tempfile
        path=Path(__file__).parent/'generate.py'
        spec=importlib.util.spec_from_file_location('film_native_selection_generator',path)
        module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
        for firmware,setting,address in (('x70-110',0x19a,0xca6d7c),('xe2-411',0x198,0xcbf190)):
            with self.subTest(firmware=firmware),tempfile.TemporaryDirectory() as directory:
                module.generate(Path(directory),firmware)
                header=(Path(directory)/'film_gen.h').read_text()
                self.assertIn(f'#define FILM_NATIVE_SETTING {setting:#x}u',header)
                self.assertIn(f'#define FILM_NATIVE_VALUE_ADDRESS {address:#x}u',header)

    def test_capture_film_follows_each_bodys_makernote_selector(self):
        # X20: sub r3, r3, #1; cmp r3, #0xb dispatch over capture +0x5b8.
        for firmware,offset in (('x70-110',0x50c),('xe2s-111',0x51c),('x20-103',0x5b8)):
            with self.subTest(firmware=firmware):
                self.assertEqual(capture_film_offset(firmware),offset)

    def test_leaf_scalar_setter_names_the_film_field(self):
        # X20 ui_input_set_fsim 0x631394: str r0, [r3, #0x134] into input state 0x91f4f8;
        # the per-mode bracket stores start at +0x410.
        self.assertEqual(store_fields(selected_stock('x20-103')),[0x91f62c,0x91f908])

    def test_raw_conversion_generator_names_the_body_setting_and_built_choices(self):
        import importlib.util
        import tempfile
        path=Path(__file__).parent/'raw-conversion/generate.py'
        spec=importlib.util.spec_from_file_location('film_raw_conversion_generator',path)
        module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
        generate=module.generate
        for firmware,setting in (('x70-110',0x30d),('xe2s-111',0x307)):
            with self.subTest(firmware=firmware),tempfile.TemporaryDirectory() as directory:
                generate(Path(directory),firmware,('film-sims',))
                text=(Path(directory)/'film_raw_conversion.generated.h').read_text()
                for line in (f'#define FILM_RAW_SETTING {setting:#x}','#define FILM_RAW_BUILTINS 1',
                             '#define FILM_RAW_CARDS 0'):
                    self.assertIn(line,text)

    def test_preference_generator_tracks_the_canonical_film_catalog(self):
        import importlib.util
        import tempfile
        path=Path(__file__).parents[1]/'stock-settings/exr2/narrow-film-field/generate.py'
        spec=importlib.util.spec_from_file_location('narrow_film_field_generator',path)
        module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
        generate=module.generate
        for firmware in ('xe2-411','xe2s-111'):
          with self.subTest(firmware=firmware),tempfile.TemporaryDirectory() as directory:
            inputs=generate(Path(directory),firmware)
            self.assertIn('decomp/mods/lib/films/generate.py',inputs)
            text=(Path(directory)/'film_preference.generated.h').read_text()
            for line in ('#define FILM_PREFERENCE_SETTING 0x198',
                         '#define FILM_PREFERENCE_BKT1_SETTING 0x19b',
                         '#define FILM_PREFERENCE_BKT2_SETTING 0x19c',
                         '#define FILM_PREFERENCE_BKT3_SETTING 0x19d',
                         '#define FILM_PREFERENCE_BUILTIN_COUNT 10',
                         '#define FILM_PREFERENCE_CARD_KEY_FIRST 24',
                         '#define FILM_PREFERENCE_CARD_ID_FIRST 200'):
                self.assertIn(line,text)

    def test_preference_adapter_preserves_every_existing_target_dependency_selection(self):
        from decomp.tools import mod
        root=Path(__file__).resolve().parents[4]
        library=mod.load_lib('films/picker')
        for path in (root/'decomp/mods/targets').glob('*.json'):
            with self.subTest(target=path.stem):
                if path.stem not in library['meta']['target_libs']:
                    with self.assertRaises(mod.TargetLibraryError):
                        mod._target_libraries(library,dict(name=path.stem),required=True)
                    continue
                self.assertEqual(mod._target_libraries(library,dict(name=path.stem),required=True),
                    ([] if path.stem=='x30-103' else
                     ['films/description-plate','films/raw-conversion'] if path.stem=='x100t-111' else
                     ['films/icon-packs'] if path.stem=='x70-110' else
                     ['films/description-plate'])+
                    (['stock-settings/exr2/narrow-film-field'] if path.stem in ('xe2-411','xe2s-111') else [])+
                    (['films/raw-conversion'] if path.stem in ('x30-103','x70-110','xe2-411','xe2s-111') else []))

    def test_source_keys_stay_identical_and_sibling_keeps_its_field_indexes(self):
        source,source_rules,inputs,_ = compatibility_table('x70-110')
        target,target_rules,target_count,receipt = compatibility_table('xe2s-111')
        self.assertEqual(source[:3],[0,29,24])
        self.assertEqual(target[:3],[0,36,30])
        self.assertEqual((inputs,target_count),(3,3))
        self.assertEqual(source[3:],target[3:])
        self.assertEqual(source_rules,target_rules)
        self.assertIn(stock_facts.facts_input('xe2s-111'),receipt)

    def test_every_native_occurrence_uses_its_target_node_and_value_address(self):
        source=selected_stock('x70-110')
        for name in [f'ui_film_picker_{n}_node' for n in range(6)]+['ui_film_picker_5_alternate_node']:
            node=source.symbol(name);descriptor=source.native_node(node);setting=descriptor[2]
            bracket=setting-(0x19d if setting<0x1a0 else 0x1a0)
            same=native_setting('x70-110',name,bracket)
            expected=0xca6cf0+(0x8c if setting==0x19a else 0x698+4*bracket)
            self.assertEqual((same['node'],same['setting'],same['value'],same['parent']),
                             (node,setting,expected,descriptor[5]))
            other=native_setting('xe2s-111',name,bracket)
            self.assertEqual(other['setting'],setting-2)
            self.assertEqual(other['value'],0xcc7e90 if setting==0x19a else 0xcc849c+4*bracket)
            self.assertNotEqual(other['node'],same['node'])
            # X30: 44-byte nodes, one bracket slot and one-argument setter per mode.
            # The film value is input state +0x88, written by the eModeFsim setter 0x901968.
            x30=native_setting('x30-103',name,bracket)
            self.assertEqual(x30['setting'],0x193 if setting==0x19a else 0x195+bracket)
            self.assertEqual(x30['value'],0xcdf3c8 if setting==0x19a else 0xcdf9c4+4*bracket)
            self.assertEqual(x30['node'],selected_stock('x30-103').symbol(name))

    def test_wrong_bracket_identity_refuses(self):
        with self.assertRaisesRegex(StockInputError,'named bracket slot'):
            native_setting('xe2s-111','ui_film_picker_0_node',0)

    def test_partial_bracket_slot_layout_refuses(self):
        stock=selected_stock('x70-110')
        rows={k:v for k,v in stock.rows.items() if k!='ui_film_bracket_4_conversion_slot'}
        with patch.object(stock,'rows',rows):
            with self.assertRaisesRegex(StockInputError,'no checked bracket layout'):
                store_fields(stock)

    def test_changed_scalar_store_base_refuses(self):
        import json,struct
        stock=selected_stock('xe2s-111');read=stock.read
        end=json.loads(stock.rows['ui_input_set_fsim']['other_ranges'])[0][1]
        def changed(address,size):
            raw=bytearray(read(address,size));at=end-8
            replacement=struct.pack('<I',0xe582408c)
            for index in range(4):
                if address<=at+index<address+size:raw[at+index-address]=replacement[index]
            return bytes(raw)
        with patch.object(stock,'read',changed):
            with self.assertRaisesRegex(StockInputError,'scalar store/return'):
                store_fields(stock)



class NativeFilms(unittest.TestCase):
    def test_picker_values_name_x70_films_through_the_conversion_code_column(self):
        # X20 6 = PRO Neg. Hi (X70 12), 5 = Std (11), 11 = MONOCHROME (7), 12 = SEPIA (5).
        films = native_films(selected_stock('x20-103'), X20_VALUES, Q_PICKER)
        self.assertEqual(films, {0: 0, 3: 3, 1: 1, 6: 12, 5: 11, 11: 7, 9: 9, 8: 8, 10: 10, 12: 5})
        x70 = [0, 3, 1, 13, 12, 11, 7, 9, 8, 10, 5]
        self.assertEqual(native_films(selected_stock('x70-110'), x70), {v: v for v in x70})

    def test_a_q_bitmap_of_another_film_refuses(self):
        rows = stock_inputs.conversion_rows
        def swapped(*args):
            result = rows(*args)
            result[5], result[6] = result[6], result[5]
            return result
        with patch.object(stock_inputs, 'conversion_rows', swapped):
            with self.assertRaisesRegex(StockInputError, 'Q bitmap of film value'):
                native_films(selected_stock('x20-103'), X20_VALUES, Q_PICKER)

    def test_picker_records_follow_the_located_record_width(self):
        self.assertEqual([record_words(selected_stock(firmware)) for firmware in ('x70-110', 'xt1-552', 'x20-103')],
                         [8, 5, 4])


if __name__ == '__main__':
    unittest.main()
