"""MORE uses exact checked X-E2 native leaf identities; changed ROM is refused.

Pins are from the independent02fd native inventory/static audit, not generated
output. No initialized English catalog, native transaction or camera proof is
implied. One StockInputs instance owns the mapped spans and baseline graph.
Mutation proxies alter reads at the generator boundary while retaining that
checked baseline graph, isolating its fail-closed ROM admission guards.
"""
import hashlib
import importlib.util
import json
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch

HERE = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('more_shooting_inputs_generator',
                                            HERE / 'generate_more_shooting_options.py')
generator = importlib.util.module_from_spec(spec)
spec.loader.exec_module(generator)

FIRMWARE_SHA256 = 'd324e1475dd99d5ebace3bf689262df671829adb32262ba13cd9b0743ca99bb7'
ROOT = 0xaa8ff8
# macro, target setting name, setting ID, root key, root caption, popup,
# option keys, label captions, summary captions, children, records,
# descriptor/children-with-END/records SHA256.
StockInputs = generator.StockInputs
ROWS = (
    ('LONG_NR', 'UI_SETP_R_NOISE_DEC', 36, 102, 1103, 11033840, (0, 1), (1104, 1105), (1106, 1107), 11112084, 11063240, 'fb9141216fedb9a52aba7d256b289f1f8c615e71456891a13c9f76f3353b76ac', '6902eb6607d447a654bc5330d645cbfdc671b15a340971db475a60aee7687281', 'e1cafcd3940d8666f2e72566af8e745b9feb73818d587def25b2e103f239a6c6'),
    ('AE_LOCK', 'UI_SETP_AELOCK_TYPE', 31, 87, 1193, 11158444, (0, 1), (1194, 1195), (1196, 1197), 11114100, 11178748, 'd6dd4703ef56c92197cd532cb3961be380d41c01c6db912d014c54889d10892a', '6902eb6607d447a654bc5330d645cbfdc671b15a340971db475a60aee7687281', 'b48f4ac4e845de3d4c39d50dcb744c5a3281940595ad78b0aa8d4c397cbf9266'),
    ('AF_LOCK', 'UI_SETP_AEAF_LOCK', 223, 84, 1199, 11178140, (1, 2), (1201, 1202), (1204, 1205), 11135820, 11045168, '735307cb5af3d0304b1e83b46f5fd78b0860f090fcebd1e06b5a206b8eb7a2cc', '8b05c00eab37852f50b4dedfba07066ae356cab5e6dbce0ed98e24692ce8828f', '2d43c4fb7658c2891e5f0c5b31761fcc17a365b410a29c537d5677a146c268e1'),
    ('LMO', 'UI_SETP_LEQ', 385, 103, 2989, 11181748, (0, 1), (2990, 2991), (2992, 2993), 11110644, 11137588, 'df0b799fb974cbd29e45d3f68d4b5d39847e305a34e5ef62f81e814ff8e3de24', '6902eb6607d447a654bc5330d645cbfdc671b15a340971db475a60aee7687281', 'b075ba20e493063b485630caa62dd6ff08377bee935cc71faa84c48c7d80a4df'),
    ('WITHOUT_LENS', 'UI_SETP_UNMOUNT_SHUTTER', 171, 10, 2767, 11047340, (0, 1), (2768, 2769), (2770, 2771), 11141136, 11029380, 'c2ebd7ec9ff5f70a1cd64e440fb8702d5d053de1ed852dbf17153b5ce35689bd', '6902eb6607d447a654bc5330d645cbfdc671b15a340971db475a60aee7687281', '41e7e051c29030ebc612f86c44b95f27016c21df335a8d02b8bf01111c1dd57c'),
    ('APERTURE', 'UI_SETP_FNUM', 542, 111, 2688, 11051384, (0, 1, 2), (2689, 2690, 2691), (2692, 2693, 2694), 11064056, 11198968, 'c54b7c6b419c048e6d7cbeae8c25e93a34ae818e164e879911e957d6763bd6c2', '11b2065973ff56513218b62fbcba2e2aff31f2c20b91e8c68705538cf39e04f2', 'f57057127cab4ba69d9b7c447d9f08fa7dc8f11a3f7f59ed9439b21cc267b5c6'),
)


class ReadMutation:
    """Fresh overlay over one real immutable mapped image, never copied firmware."""
    def __init__(self, original, words=(), root=None):
        self.original = original
        self.bytes = {address + i: byte for address, value in words
                      for i, byte in enumerate(struct.pack('<I', value))}
        self.root = root
        self.inputs = dict(original.inputs)

    def __getattr__(self, name):
        return getattr(self.original, name)

    def read(self, address, size):
        raw = self.original.read(address, size)
        return bytes(self.bytes.get(address + i, byte) for i, byte in enumerate(raw))

    def word(self, address):
        return struct.unpack('<I', self.read(address, 4))[0]

    def native_node(self, address):
        return StockInputs.native_node(self, address)

    def symbol(self, name):
        if name == 'ui_shooting_menu_node' and self.root is not None:
            return self.root
        return self.original.symbol(name)


class MoreShootingInputs(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.stock = generator.StockInputs('xe2-411')
        # Materialize once. Every mutation shares these immutable bytes and
        # already qualified stock graph; there is no new firmware/cache loader.
        cls.stock.spans
        cls.stock.graph
        cls.stock.setting_names

    def generate(self, out, source):
        with patch.object(generator, 'StockInputs', return_value=source):
            return generator.generate(out, 'xe2-411')

    def assert_refused(self, source):
        with tempfile.TemporaryDirectory() as directory:
            out = Path(directory) / 'generated'
            with self.assertRaises(generator.StockInputError):
                self.generate(out, source)
            self.assertFalse((out / 'more_shooting_options.generated.h').exists())
            self.assertFalse((out / 'more_shooting_options.generated.json').exists())

    def test_actual_qualified_native_choices_and_bounded_tables(self):
        self.assertEqual(self.stock.entry['source']['sha256'], FIRMWARE_SHA256)
        self.assertEqual(self.stock.symbol('ui_shooting_menu_node'), ROOT)
        self.assertEqual(len(self.stock.graph.nodes[ROOT]['rows']), 34)
        with tempfile.TemporaryDirectory() as directory:
            out = Path(directory)
            inputs = self.generate(out, self.stock)
            header = (out / 'more_shooting_options.generated.h').read_text()
            receipt = json.loads((out / 'more_shooting_options.generated.json').read_text())
        self.assertIn('#define FM_MORE_SHOOTING_SUPPORTED 1', header)
        self.assertTrue(receipt['supported'])
        self.assertEqual(receipt['firmware_sha256'], FIRMWARE_SHA256)
        self.assertEqual(receipt['root'], ROOT)
        self.assertEqual(set(receipt['rows']), {row[0] for row in ROWS})
        self.assertIn('decomp/mods/menu-order/generate_more_shooting_options.py', inputs)
        for (macro, name, setting, key, caption, popup, keys, captions, summaries,
             children, records, node_hash, children_hash, records_hash) in ROWS:
            with self.subTest(row=macro):
                self.assertEqual(self.stock.setting_names[setting], name)
                emitted = receipt['rows'][macro]
                self.assertEqual({field: emitted[field] for field in
                                  ('setting', 'key', 'caption', 'popup', 'keys')},
                                 dict(setting=setting, key=key, caption=caption,
                                      popup=popup, keys=list(keys)))
                for field, value in [('SETTING', setting), ('KEY', key),
                                     ('CAPTION', caption), ('POPUP', popup)]:
                    self.assertIn(f'#define FM_MORE_{macro}_{field} {value:#x}u', header)
                self.assertIn(f'#define FM_MORE_{macro}_CHOICE_COUNT {len(keys)}u\n', header)
                choice_keys = ', '.join(f'{key}u' for key in keys)
                self.assertIn(f'#define FM_MORE_{macro}_CHOICE_KEYS {choice_keys}\n', header)
                for address, size, expected in [(popup, 36, node_hash),
                        (children, 8 * (len(keys) + 1), children_hash),
                        (records, 32 * len(keys), records_hash)]:
                    self.assertEqual(hashlib.sha256(self.stock.read(address, size)).hexdigest(), expected)
                actual = [struct.unpack('<2I', self.stock.read(children + 8 * i, 8))
                          for i in range(len(keys) + 1)]
                self.assertEqual(actual, [(key, 0) for key in keys] + [(0x7ffffffe, 0)])
                actual_records = [struct.unpack('<8I', self.stock.read(records + 32 * i, 32))
                                  for i in range(len(keys))]
                self.assertEqual(tuple(record[0] for record in actual_records), captions)
                self.assertEqual(tuple(record[1] for record in actual_records), summaries)
                # APERTURE's stock non-text artwork words are also hash-pinned
                # above; checking caption IDs alone must not admit stripped rows.

    def test_other_bodies_emit_disabled_header_without_loading_stock_inputs(self):
        for firmware in ('x70-110', 'xe2s-111', 'xt1-552'):
            with self.subTest(firmware=firmware), tempfile.TemporaryDirectory() as directory:
                with patch.object(generator, 'StockInputs',
                                  side_effect=AssertionError('unsupported body loaded native inputs')):
                    generator.generate(Path(directory), firmware)
                header = (Path(directory) / 'more_shooting_options.generated.h').read_text()
                receipt = json.loads((Path(directory) / 'more_shooting_options.generated.json').read_text())
                self.assertIn('#define FM_MORE_SHOOTING_SUPPORTED 0', header)
                self.assertNotIn('#define FM_MORE_LONG_NR_', header)
                self.assertEqual(receipt, dict(firmware_id=firmware, supported=False))

    def test_changed_real_popup_descriptor_is_refused_for_each_row(self):
        for row in ROWS:
            macro, _, setting, _, _, popup = row[:6]
            for offset, changed in [(0, 0), (4, 1), (8, setting ^ 1),
                                    (12, 6), (16, 1), (20, ROOT + 4)]:
                with self.subTest(row=macro, descriptor_offset=offset):
                    self.assert_refused(ReadMutation(self.stock, [(popup + offset, changed)]))

    def test_changed_real_leaf_key_child_or_end_is_refused(self):
        for row in ROWS:
            macro, keys, children = row[0], row[6], row[9]
            changes = [('key', children, keys[0] ^ 1),
                       ('child', children + 4, ROOT),
                       ('end', children + 8 * len(keys), 0),
                       ('end_child', children + 8 * len(keys) + 4, ROOT)]
            for kind, address, value in changes:
                with self.subTest(row=macro, mutation=kind):
                    self.assert_refused(ReadMutation(self.stock, [(address, value)]))

    def test_changed_real_option_record_is_refused(self):
        for row in ROWS:
            with self.subTest(row=row[0]):
                self.assert_refused(ReadMutation(self.stock, [(row[10], row[7][0] ^ 1)]))
        # Preserve APERTURE's actual native artwork as well as its text.
        self.assert_refused(ReadMutation(self.stock, [(0xaae1f8 + 20, self.stock.word(0xaae1f8 + 20) ^ 1)]))

    def test_changed_shooting_root_role_is_refused(self):
        self.assert_refused(ReadMutation(self.stock, root=ROOT + 4))


if __name__ == '__main__':
    unittest.main()
