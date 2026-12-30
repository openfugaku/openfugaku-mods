#!/usr/bin/env python3
"""Checked X-E2 stock leaf choices for MORE SHOOTING OPTIONS."""
from hashlib import sha256
import json
from pathlib import Path
import struct

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, StockInputError, run_generator

# Independently reviewed stock ROM tables; not learned from generated output.
QUALIFIED = {'xe2-411': {'firmware_sha256': 'd324e1475dd99d5ebace3bf689262df671829adb32262ba13cd9b0743ca99bb7',
             'root': {'address': 11177976,
                      'tables': [{'address': 11177976,
                                  'size': 36,
                                  'sha256': 'd354fb380286e8a8c1b7775a09bd6af71194c0065df9254b2735d72fb49e81fe'},
                                 {'address': 11028600,
                                  'size': 280,
                                  'sha256': '8ddc6def009dd0d75a485a1ac2132da8725ac5a02c51ddb1d3ddf9b9840d7e2e'},
                                 {'address': 11124968,
                                  'size': 1088,
                                  'sha256': 'aef809da096f1dae231a34a8a830f884f6148581cdfe631241429777f1cc8f8f'}]},
             'rows': {'LONG_NR': {'setting_name': 'UI_SETP_R_NOISE_DEC',
                                  'setting': 36,
                                  'key': 102,
                                  'popup': 11033840,
                                  'caption': 1103,
                                  'keys': [0, 1],
                                  'tables': [{'address': 11033840,
                                              'size': 36,
                                              'sha256': 'fb9141216fedb9a52aba7d256b289f1f8c615e71456891a13c9f76f3353b76ac'},
                                             {'address': 11112084,
                                              'size': 24,
                                              'sha256': '6902eb6607d447a654bc5330d645cbfdc671b15a340971db475a60aee7687281'},
                                             {'address': 11063240,
                                              'size': 64,
                                              'sha256': 'e1cafcd3940d8666f2e72566af8e745b9feb73818d587def25b2e103f239a6c6'}]},
                      'AE_LOCK': {'setting_name': 'UI_SETP_AELOCK_TYPE',
                                  'setting': 31,
                                  'key': 87,
                                  'popup': 11158444,
                                  'caption': 1193,
                                  'keys': [0, 1],
                                  'tables': [{'address': 11158444,
                                              'size': 36,
                                              'sha256': 'd6dd4703ef56c92197cd532cb3961be380d41c01c6db912d014c54889d10892a'},
                                             {'address': 11114100,
                                              'size': 24,
                                              'sha256': '6902eb6607d447a654bc5330d645cbfdc671b15a340971db475a60aee7687281'},
                                             {'address': 11178748,
                                              'size': 64,
                                              'sha256': 'b48f4ac4e845de3d4c39d50dcb744c5a3281940595ad78b0aa8d4c397cbf9266'}]},
                      'AF_LOCK': {'setting_name': 'UI_SETP_AEAF_LOCK',
                                  'setting': 223,
                                  'key': 84,
                                  'popup': 11178140,
                                  'caption': 1199,
                                  'keys': [1, 2],
                                  'tables': [{'address': 11178140,
                                              'size': 36,
                                              'sha256': '735307cb5af3d0304b1e83b46f5fd78b0860f090fcebd1e06b5a206b8eb7a2cc'},
                                             {'address': 11135820,
                                              'size': 24,
                                              'sha256': '8b05c00eab37852f50b4dedfba07066ae356cab5e6dbce0ed98e24692ce8828f'},
                                             {'address': 11045168,
                                              'size': 64,
                                              'sha256': '2d43c4fb7658c2891e5f0c5b31761fcc17a365b410a29c537d5677a146c268e1'}]},
                      'LMO': {'setting_name': 'UI_SETP_LEQ',
                              'setting': 385,
                              'key': 103,
                              'popup': 11181748,
                              'caption': 2989,
                              'keys': [0, 1],
                              'tables': [{'address': 11181748,
                                          'size': 36,
                                          'sha256': 'df0b799fb974cbd29e45d3f68d4b5d39847e305a34e5ef62f81e814ff8e3de24'},
                                         {'address': 11110644,
                                          'size': 24,
                                          'sha256': '6902eb6607d447a654bc5330d645cbfdc671b15a340971db475a60aee7687281'},
                                         {'address': 11137588,
                                          'size': 64,
                                          'sha256': 'b075ba20e493063b485630caa62dd6ff08377bee935cc71faa84c48c7d80a4df'}]},
                      'WITHOUT_LENS': {'setting_name': 'UI_SETP_UNMOUNT_SHUTTER',
                                       'setting': 171,
                                       'key': 10,
                                       'popup': 11047340,
                                       'caption': 2767,
                                       'keys': [0, 1],
                                       'tables': [{'address': 11047340,
                                                   'size': 36,
                                                   'sha256': 'c2ebd7ec9ff5f70a1cd64e440fb8702d5d053de1ed852dbf17153b5ce35689bd'},
                                                  {'address': 11141136,
                                                   'size': 24,
                                                   'sha256': '6902eb6607d447a654bc5330d645cbfdc671b15a340971db475a60aee7687281'},
                                                  {'address': 11029380,
                                                   'size': 64,
                                                   'sha256': '41e7e051c29030ebc612f86c44b95f27016c21df335a8d02b8bf01111c1dd57c'}]},
                      'APERTURE': {'setting_name': 'UI_SETP_FNUM',
                                   'setting': 542,
                                   'key': 111,
                                   'popup': 11051384,
                                   'caption': 2688,
                                   'keys': [0, 1, 2],
                                   'tables': [{'address': 11051384,
                                               'size': 36,
                                               'sha256': 'c54b7c6b419c048e6d7cbeae8c25e93a34ae818e164e879911e957d6763bd6c2'},
                                              {'address': 11064056,
                                               'size': 32,
                                               'sha256': '11b2065973ff56513218b62fbcba2e2aff31f2c20b91e8c68705538cf39e04f2'},
                                              {'address': 11198968,
                                               'size': 96,
                                               'sha256': 'f57057127cab4ba69d9b7c447d9f08fa7dc8f11a3f7f59ed9439b21cc267b5c6'}]}}}}
END = 0x7ffffffe
MAX_VALUES = 3


def require(condition, message):
    if not condition:
        raise StockInputError('MORE SHOOTING OPTIONS: ' + message)


def pin(firmware, address, size, expected):
    require(size > 0 and sha256(firmware.read(address, size)).hexdigest() == expected,
            f'stock table pin changed at {address:#x}')


def generate(out, firmware_id):
    inputs = {}
    for path in (HERE / 'generate_more_shooting_options.py', HERE / 'assets.json',
                 ROOT / 'decomp/mods/lib/resources/stock_choice_inputs.py',
                 ROOT / 'tools/firmware_registry.py', ROOT / 'emulator/viewer/stock_menu.py'):
        inputs[str(path.relative_to(ROOT))] = sha256(path.read_bytes()).hexdigest()
    header = ['/* Generated from checked selected-firmware stock menu tables. */',
              '#ifndef FM_MORE_SHOOTING_GENERATED_H', '#define FM_MORE_SHOOTING_GENERATED_H']
    receipt = dict(firmware_id=firmware_id, supported=False)
    if firmware_id not in QUALIFIED:
        header.append('#define FM_MORE_SHOOTING_SUPPORTED 0')
    else:
        expected = QUALIFIED[firmware_id]
        firmware = StockInputs(firmware_id)
        require(firmware.entry['source']['sha256'] == expected['firmware_sha256'],
                'registered firmware identity changed')
        root = firmware.symbol('ui_shooting_menu_node')
        require(root == expected['root']['address'], 'shooting root role differs')
        # native_node proves the selected compiled C node ABI against located layout.
        words = firmware.native_node(root)
        require(words[:5] == (1, 0, 5, 7, 0), 'shooting root kind/setting/pitch/flags differ')
        graph = firmware.graph
        require(root in graph.nodes, 'shooting root is not in checked stock graph')
        for table in expected['root']['tables']:
            pin(firmware, table['address'], table['size'], table['sha256'])
        root_rows = graph.nodes[root]['rows']
        require(len({row['key'] for row in root_rows}) == len(root_rows), 'duplicate root key')
        generated = {}
        by_name = {name: number for number, name in firmware.setting_names.items()}
        for macro, row in expected['rows'].items():
            setting = by_name.get(row['setting_name'])
            require(setting == row['setting'], 'setting name identity changed: ' + macro)
            found = [r for r in root_rows if r['key'] == row['key']]
            require(len(found) == 1, 'root row is not unique: ' + macro)
            setting_rows = [r for r in root_rows if r['child'] and firmware.native_node(r['child'])[2] == setting]
            require(len(setting_rows) == 1 and setting_rows[0]['key'] == row['key'],
                    'setting does not uniquely own this shooting row: ' + macro)
            popup = found[0]['child']
            require(popup == row['popup'], 'root child role differs: ' + macro)
            node = firmware.native_node(popup)
            require(node[:6] == (1, 0, setting, 7, 0, root),
                    'popup native kind/setting/pitch/flags/parent differ: ' + macro)
            for table in row['tables']:
                pin(firmware, table['address'], table['size'], table['sha256'])
            children = []
            for index in range(MAX_VALUES + 1):
                key, child = struct.unpack('<2I', firmware.read(node[6] + 8 * index, 8))
                if key == END:
                    require(child == 0, 'popup terminator child is not null: ' + macro)
                    break
                require(index < MAX_VALUES and child == 0, 'popup is not a bounded flat leaf: ' + macro)
                children.append(key)
            require(children == row['keys'] and len(set(children)) == len(children),
                    'popup option keys/order differ: ' + macro)
            caption = found[0]['record'][0]
            require(caption == row['caption'] and 0 < caption < 0x10000,
                    'root caption identity differs: ' + macro)
            generated[macro] = dict(setting=setting, key=row['key'], caption=caption, popup=popup,
                                    keys=children, native_transaction='WRAPPED_STOCK')
            for field in ('setting', 'key', 'caption', 'popup'):
                header.append(f'#define FM_MORE_{macro}_{field.upper()} {generated[macro][field]:#x}u')
            header.append(f'#define FM_MORE_{macro}_CHOICE_COUNT {len(children)}u')
            keys = ', '.join(f'{key}u' for key in children)
            header.append(f'#define FM_MORE_{macro}_CHOICE_KEYS {keys}')
        header.append('#define MORE_SHOOTING_ICON 0xf178u')
        header.append('#define FM_MORE_SHOOTING_SUPPORTED 1')
        inputs.update(firmware.inputs)
        receipt.update(supported=True, firmware_sha256=expected['firmware_sha256'],
                       root=root, rows=generated, checked_tables=expected)
    header.append('#endif')
    out.mkdir(parents=True, exist_ok=True)
    (out / 'more_shooting_options.generated.h').write_text('\n'.join(header) + '\n')
    (out / 'more_shooting_options.generated.json').write_text(json.dumps(receipt, indent=2) + '\n')
    return inputs


if __name__ == '__main__':
    run_generator(generate)
