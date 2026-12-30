"""EXR II bindings use the selected body's checked setting catalog."""
import importlib.util
import json
from types import SimpleNamespace
import pytest
from pathlib import Path


def test_mf_assist_and_peaking_per_body():
    root = Path(__file__).resolve().parents[5]
    script = root / 'decomp/mods/lib/stock-settings/exr2/generate.py'
    spec = importlib.util.spec_from_file_location('stock_settings_exr2_generate', script)
    generator = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(generator)
    for body, version, expected in [('x70', '1.10', 0x21e), ('xe2', '4.11', 0x21c),
                                    ('xe2s', '1.11', 0x21c)]:
        path = root / 'fujimod/catalog/firmware' / body / version / 'ui-setting-names.generated.json'
        names = json.loads(path.read_text())['ui_setting_names']
        assert f'#define FM_STOCK_SETTING_MF_ASSIST_AND_PEAKING {expected:#x}u' in generator.setting_lines(names, body)
        generator.check_mf_setting(names, {expected: 'UI_SETP_MF_ASSIST_AND_PEAKING'}, body)
        with pytest.raises(ValueError, match='catalog differs'):
            generator.check_mf_setting(names, {expected: 'UI_SETP_MF_ASSIST'}, body)


def test_x70_quality_requires_checked_popup():
    root = Path(__file__).resolve().parents[5]
    spec = importlib.util.spec_from_file_location('stock_settings_quality_generate',
        root / 'decomp/mods/lib/stock-settings/exr2/generate.py')
    generator = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(generator)
    rows = [{'key': key, 'record': [0, 821 + key]} for key in range(5)]
    native = SimpleNamespace(graph=SimpleNamespace(nodes={1: {'setting': 400, 'kind': 4, 'rows': rows}}))
    settings = {'UI_SETP_QUALITY': 400}
    lines = generator.quality_lines(native, settings, 'x70-110')
    assert lines[:2] == ['#define FM_STOCK_QUALITY_NAME_COUNT 5u',
                         '#define FM_STOCK_QUALITY_CAPTION_FIRST 821u']
    rows[2]['record'][1] += 1
    with pytest.raises(ValueError, match='popup differs'):
        generator.quality_lines(native, settings, 'x70-110')
    lines = generator.quality_lines(native, settings, 'xe2-411')
    assert lines[:2] == ['#define FM_STOCK_QUALITY_NAME_COUNT 0u',
                         '#define FM_STOCK_QUALITY_CAPTION_FIRST 0u']


def test_popup_layout_requires_supported_native_rows():
    root = Path(__file__).resolve().parents[5]
    spec = importlib.util.spec_from_file_location('stock_settings_popup_generate',
        root / 'decomp/mods/lib/stock-settings/exr2/generate.py')
    generator = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(generator)
    descriptor = {'child_bytes': 8, 'record_bytes': 32, 'end_key': 0x7ffffffe}
    native = SimpleNamespace(optional_fact=lambda name: {'descriptor': descriptor} if name == 'menu_tree' else None)
    assert generator.popup_lines(native, 'test') == ['#define FM_STOCK_POPUP_RECORD_BYTES 32u']
    for field, invalid in [('child_bytes', 16), ('record_bytes', 6), ('end_key', 0)]:
        original = descriptor[field]
        descriptor[field] = invalid
        with pytest.raises(ValueError, match='unsupported stock popup layout'):
            generator.popup_lines(native, 'test')
        descriptor[field] = original
    assert generator.popup_lines(SimpleNamespace(optional_fact=lambda name: None), 'test') == [
        '#define FM_STOCK_POPUP_RECORD_BYTES 0u']


def test_lcd_levels_are_qualified_per_target():
    root = Path(__file__).resolve().parents[5]
    spec = importlib.util.spec_from_file_location('stock_settings_lcd_generate',
        root / 'decomp/mods/lib/stock-settings/exr2/generate.py')
    generator = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(generator)
    settings = {'UI_SETP_LCD_BRIGHTNESS': 53, 'UI_SETP_LCD_CHROMA': 56}
    assert generator.lcd_lines(settings, 'x70-110') == [
        '#define FM_STOCK_LEVEL_BRIGHTNESS_SETTING 53u', '#define FM_STOCK_LEVEL_COLOR_SETTING 56u']
    xe2 = {'UI_SETP_LCD_BRIGHTNESS': 52, 'UI_SETP_EVF_CONTROL': 51, 'UI_SETP_EVF_BRIGHTNESS': 53}
    assert generator.lcd_lines(xe2, 'xe2-411') == [
        '#define FM_STOCK_LEVEL_BRIGHTNESS_SETTING 52u', '#define FM_STOCK_LEVEL_COLOR_SETTING 0u',
        '#define FM_STOCK_LEVEL_EVF_SETTING 53u', '#define FM_STOCK_LEVEL_EVF_ROW 51u']

    def same_levels(path):
        return {'other': json.loads(path.read_bytes())['xe2-411']}

    assert generator.lcd_lines(xe2, 'other', same_levels) == generator.lcd_lines(xe2, 'xe2-411')
    with pytest.raises(generator.StockInputError, match='brightness settings differ'):
        generator.lcd_lines({**xe2, 'UI_SETP_EVF_BRIGHTNESS': 52}, 'xe2-411')
    # The same catalog numbers alone do not qualify another target.
    assert generator.lcd_lines(xe2, 'xe2s-111') == [
        '#define FM_STOCK_LEVEL_BRIGHTNESS_SETTING 0u', '#define FM_STOCK_LEVEL_COLOR_SETTING 0u']


def test_digital_focal_length_binding_checks_the_x70_catalog():
    root = Path(__file__).resolve().parents[5]
    spec = importlib.util.spec_from_file_location('stock_settings_tele_generate',
        root / 'decomp/mods/lib/stock-settings/exr2/generate.py')
    generator = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(generator)
    name = 'UI_SETP_SUPER_RESOLUTION_ZOOM_STEP'
    assert generator.tele_lines({name: 20}, {20: name}, 'x70-110') == ['#define FM_STOCK_TELE_SETTING 20u']
    with pytest.raises(ValueError, match='catalog differs'):
        generator.tele_lines({name: 20}, {20: 'other'}, 'x70-110')
    assert generator.tele_lines({}, {}, 'xe2-411') == ['#define FM_STOCK_TELE_SETTING 0u']


def test_ui_task_binding_checks_creation_instructions():
    root = Path(__file__).resolve().parents[5]
    spec = importlib.util.spec_from_file_location('stock_settings_task_generate',
        root / 'decomp/mods/lib/stock-settings/exr2/generate.py')
    generator = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(generator)
    addresses = {'ui_create_task_for_range30_5c': 0x1000,
                 'ui_record_dispatch_loop_candidate': 0xf87a9c,
                 'dispatch_current_task': 0x2000, 'interface_core_index': 0x3000}
    chunks = {0x1030: bytes.fromhex('0130a0e328300be5'),
              0x1054: bytes.fromhex('9c3a07e3f83040e318300be5')}
    native = SimpleNamespace(symbol=addresses.__getitem__, read=lambda address, size: chunks[address][:size])
    assert generator.ui_task_lines(native, 'x70-110') == [
        '#define FM_STOCK_UI_TASK_NUMBER 1u', '#define FM_STOCK_UI_CURRENT_TASK_ADDRESS 0x2000u',
        '#define FM_STOCK_UI_CORE_INDEX_ADDRESS 0x3000u']
    chunks[0x1030] = b'\0' * 8
    with pytest.raises(ValueError, match='UI task creation differs'):
        generator.ui_task_lines(native, 'x70-110')
    chunks[0x1030] = bytes.fromhex('0130a0e328300be5')
    chunks[0x1054] = bytes.fromhex('c4350de3fa3040e318300be5')
    addresses['ui_record_dispatch_loop_candidate'] = 0xfad5c4
    assert generator.ui_task_lines(native, 'xe2s-111') == [
        '#define FM_STOCK_UI_TASK_NUMBER 1u', '#define FM_STOCK_UI_CURRENT_TASK_ADDRESS 0x2000u',
        '#define FM_STOCK_UI_CORE_INDEX_ADDRESS 0x3000u']
    addresses['ui_record_dispatch_loop_candidate'] += 4
    with pytest.raises(ValueError, match='UI task creation differs'):
        generator.ui_task_lines(native, 'xe2s-111')
    for firmware_id, entry in (('xt10-131', 0xfad3b0), ('x30-103', 0xfc4a24)):
        addresses['ui_record_dispatch_loop_candidate'] = entry
        # The entry symbol matches this body, but the instructions still load the X-E2S address.
        with pytest.raises(ValueError, match='UI task creation differs'):
            generator.ui_task_lines(native, firmware_id)
    assert generator.ui_task_lines(native, 'xt1-552') == [
        '#define FM_STOCK_UI_TASK_NUMBER 0u', '#define FM_STOCK_UI_CURRENT_TASK_ADDRESS 0u',
        '#define FM_STOCK_UI_CORE_INDEX_ADDRESS 0u']


def test_photometry_requires_checked_x70_codes():
    import struct
    root = Path(__file__).resolve().parents[5]
    spec = importlib.util.spec_from_file_location('stock_settings_photometry_generate',
        root / 'decomp/mods/lib/stock-settings/exr2/generate.py')
    generator = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(generator)
    rows = [(0, 0x7ffffffe, 0, 3), (1, 0x7ffffffe, 1, 4), (2, 0x7ffffffe, 2, 1)]
    native = SimpleNamespace(setting_names={640: 'UI_SETP_PHOTOMETRYMODE'},
        fact=lambda name: {'code': {'640': {'address': 0, 'count': len(rows)}}},
        read=lambda address, size: struct.pack('<4I', *rows[address // 16]))
    settings = {'UI_SETP_PHOTOMETRYMODE': 640}
    assert generator.photometry_lines(native, settings, 'x70-110') == [
        '#define FM_STOCK_PHOTOMETRY_SETTING 640u']
    rows[1] = (1, 0x7ffffffe, 2, 4)
    with pytest.raises(ValueError, match='PHOTOMETRY codes differ'):
        generator.photometry_lines(native, settings, 'x70-110')
    assert generator.photometry_lines(None, {}, 'xe2-411') == [
        '#define FM_STOCK_PHOTOMETRY_SETTING 0u']


def test_image_size_and_aspect_require_checked_codes():
    import struct
    root = Path(__file__).resolve().parents[5]
    spec = importlib.util.spec_from_file_location('stock_settings_size_generate',
        root / 'decomp/mods/lib/stock-settings/exr2/generate.py')
    generator = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(generator)
    pixel = [(size, 0x7ffffffe, size, 0) for size in range(3) for _ in range(4)]
    aspect = [(key, 0x7ffffffe, key, 0x7ffffffe) for _ in range(3) for key in range(4)]
    tables = {'395': (pixel, 1000), '399': (aspect, 2000)}
    def read(address, size):
        base = 1000 if address < 2000 else 2000
        rows = pixel if base == 1000 else aspect
        return struct.pack('<4I', *rows[(address - base) // 16])[:size]
    native = SimpleNamespace(setting_names={395: 'UI_SETP_PIXEL', 399: 'UI_SETP_ASPECT'},
        fact=lambda name: {'code': {key: {'address': address, 'count': len(rows)}
            for key, (rows, address) in tables.items()}},
        read=read)
    settings = {'UI_SETP_PIXEL': 395, 'UI_SETP_ASPECT': 399}
    assert generator.size_aspect_lines(native, settings, 'x70-110') == [
        '#define FM_STOCK_PIXEL_SETTING 395u', '#define FM_STOCK_ASPECT_SETTING 399u',
        '#define FM_STOCK_SIZE_KEYS {1u, 5u, 9u}', '#define FM_STOCK_ASPECT_KEYS {1u, 2u, 3u}']
    pixel[0] = (1, 0x7ffffffe, 0, 0)
    with pytest.raises(ValueError, match='IMAGE SIZE codes differ'):
        generator.size_aspect_lines(native, settings, 'x70-110')
    assert generator.size_aspect_lines(None, {}, 'x100t-111') == [
        '#define FM_STOCK_PIXEL_SETTING 0u', '#define FM_STOCK_ASPECT_SETTING 0u',
        '#define FM_STOCK_SIZE_KEYS {0u}', '#define FM_STOCK_ASPECT_KEYS {0u}']
