"""Bounded JPEG source identity; importer/publication behavior is separate.

The shared importer uses FM_CameraModel_name from the firmware registry.
The X-E2 additionally checks its native parser and JPEG metadata copy table.
"""
from hashlib import sha256
from pathlib import Path

from decomp.mods.lib.resources.stock_choice_inputs import ROOT, StockInputs, StockInputError, registry
from decomp.tools.content_hash_cache import file_content_digests
from tools import function_bounds, stock_facts
from tools.bringup.locators.firmware_image import FirmwareImage

HERE = Path(__file__).resolve().parent

E2_FIRMWARE_SHA256 = "d324e1475dd99d5ebace3bf689262df671829adb32262ba13cd9b0743ca99bb7"
BODIES = {'playback_decode_exif_metadata': {'unit': 'overlay4b',
                                   'address': 30680208,
                                   'ranges': [[30680208, 30681444], [30681464, 30683116]],
                                   'body_sha256': '0d563a74d992e30fe048cb307dc7ec3782a120af599cc0a595fbe5391c8026b7'},
 'exif_parse_tiff_directory': {'unit': 'overlay4a',
                               'address': 30291664,
                               'ranges': [[30291664, 30293316],
                                          [30293344, 30294044],
                                          [30294072, 30294304],
                                          [30294332, 30302272],
                                          [30302300, 30305032],
                                          [30305036, 30305908]],
                               'body_sha256': '107d42dac1b79f9cccdd09277f7b96fd89b428ab5e37a676022bbe0c9a270b75'},
 'exif_copy_parser_metadata': {'unit': 'overlay4a',
                               'address': 30290736,
                               'ranges': [[30290736, 30291224]],
                               'body_sha256': 'de7c246ca1605874e6c5f7cab396446a6eb7f7a4d0aafba51212f55d7b892df6'},
 'exif_clear_parser_slots': {'unit': 'overlay4a',
                             'address': 30291224,
                             'ranges': [[30291224, 30291408]],
                             'body_sha256': 'e784518a190b3f25f5638ab43dbc4646b6130deb3eefbac1e44884804b20c3b2'}}
WINDOWS = {'make_model': {'unit': 'overlay4a',
                'address': 30294924,
                'bytes': 76,
                'sha256': 'f567d0fb7bbd4e2b6b6be691fb0f800dc690076250bbe97f3c127f863b2614da'},
 'copy_table_dispatch': {'unit': 'overlay4a',
                         'address': 30290736,
                         'bytes': 112,
                         'sha256': '9fd4862a2b9e57f23921066296199fb6360ab67b75862ea148efe5f6f3a556f1'},
 'copy_source_bias': {'unit': 'overlay4a',
                      'address': 30291224,
                      'bytes': 192,
                      'sha256': '29201716687da510343989a61949f56f8ceb2c9cda556c7796ba7938799fcf1e'},
 'decode_bridge': {'unit': 'overlay4b',
                   'address': 30681420,
                   'bytes': 104,
                   'sha256': 'f3ae50253ccf32144f0840e5f88328a2d3a42735a7af7491578bebe931dfe845'}}
COPY_TABLE = (0x1cfbfc0, 2832, "85f42f61a894d604fd8f2843b49a4455903108d91a7b3ba370de2ecc1ced8d24")
COPY_ROWS = {0: (0x65, 0x31, 0x58, 32), 1: (0x85, 0x51, 0x78, 128), 18: (0x2ec, 0, 0x2dc, 2)}


def input_paths(firmware_id):
    paths = [Path(__file__), ROOT / 'decomp/tools/content_hash_cache.py',
             registry.load(firmware_id)['_dir'] / 'firmware.json']
    if firmware_id != 'xe2-411':
        return tuple(paths)
    entry = registry.load(firmware_id)
    paths += [entry['_dir'] / 'firmware.json', stock_facts.firmware_file(entry, 'facts.json'),
              *function_bounds.input_files(entry),
              ROOT / 'tools/function_bounds/__init__.py',
              ROOT / 'tools/bringup/locators/firmware_image.py',
              ROOT / 'decomp/mods/lib/resources/stock_choice_inputs.py',
              ROOT / 'tools/firmware_registry.py']
    for unit in ('overlay4a', 'overlay4b'):
        mapped = registry.mapped_manifest(entry, unit)
        paths += [registry.unit_path(entry, 'mapped', unit) / 'manifest.json',
                  *(registry.ROOT / section['file'] for section in mapped['sections'])]
    return tuple(dict.fromkeys(paths))


def check_body(view, name, expected):
    try:
        ranges = view.function_ranges(expected['address'])
    except ValueError as error:
        raise StockInputError('JPEG source body is absent from committed bounds: ' + name) from error
    raw = b''.join(view.read(start, end - start) for start, end in ranges)
    if (ranges != tuple(map(tuple, expected['ranges']))
            or sha256(raw).hexdigest() != expected['body_sha256']):
        raise StockInputError('JPEG source complete indexed body changed: ' + name)


def source_policy(firmware_id):
    policy = dict(firmware_id=firmware_id, make='FUJIFILM', model=registry.load(firmware_id)['model'],
                  make_offset=0x65, make_capacity=32, model_offset=0x85, model_capacity=128,
                  policy='camera-model', own_model_qualified=False,
                  scope='Registry model and shared importer offsets. Parser layout not independently checked.')
    if firmware_id == 'xe2-411':
        stock = StockInputs(firmware_id)
        if stock.entry['source']['sha256'] != E2_FIRMWARE_SHA256 or policy['model'] != 'X-E2':
            raise StockInputError('JPEG source firmware identity changed')
        views = {unit: FirmwareImage(firmware_id, unit=unit)
                 for unit in ('overlay4a', 'overlay4b')}
        importer = stock.rows.get('playback_decode_exif_metadata')
        expected_importer = BODIES['playback_decode_exif_metadata']
        if (importer is None or importer.get('other_unit', 'main') != expected_importer['unit']
                or int(importer['other_address'], 0) != expected_importer['address']):
            raise StockInputError('JPEG importer named role/unit differs')
        for name, expected in BODIES.items():
            check_body(views[expected['unit']], name, expected)
        for name, pin in WINDOWS.items():
            if sha256(views[pin['unit']].read(pin['address'], pin['bytes'])).hexdigest() != pin['sha256']:
                raise StockInputError('JPEG source consumed window changed: ' + name)
        address, size, expected = COPY_TABLE
        table = views['overlay4a']
        if sha256(table.read(address, size)).hexdigest() != expected:
            raise StockInputError('JPEG metadata copy table changed')
        rows = {key: table.words(address + key * 16, 4) for key in COPY_ROWS}
        if rows != COPY_ROWS:
            raise StockInputError('JPEG metadata identity field roles changed')
        policy.update(make_offset=rows[0][0], make_capacity=rows[0][3],
                      model_offset=rows[1][0], model_capacity=rows[1][3],
                      policy='checked-native-xe2-source-identity', own_model_qualified=True,
                      firmware_sha256=E2_FIRMWARE_SHA256, bodies=BODIES, windows=WINDOWS,
                      copy_table=dict(address=address, bytes=size, sha256=expected),
                      witness='Native-generated X-E2 JPEG parsed by original target parser; firmware-derived, not physical',
                      scope='Local identity/bridge fields only; bound record to UI session transfer unqualified')
    for field in ('make', 'model'):
        if len(policy[field].encode('ascii')) + 1 > policy[field + '_capacity']:
            raise StockInputError('JPEG source identity exceeds its native field')
    paths = input_paths(firmware_id)
    digests = file_content_digests(paths)
    if set(digests) != {str(path) for path in paths}:
        raise StockInputError('JPEG source declared input is missing')
    inputs = {str(path.relative_to(ROOT)): digests[str(path)] for path in paths}
    if firmware_id == 'xe2-411':
        inputs.update(stock.inputs)
    return policy, inputs
