"""Run the stock compatibility resolver and RAF serializer on the native ARM runtime."""
from pathlib import Path
import struct
import unittest
import pytest

from elftools.elf.elffile import ELFFile

DIRECTORY = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture
from tools.film_sim_recipes import Firmware, DEFAULT_ELF


def records(data):
    count, = struct.unpack_from('>I', data)
    result = {}
    order = []
    cursor = 4
    for _ in range(count):
        tag, length = struct.unpack_from('>HH', data, cursor)
        result[tag] = data[cursor + 4:cursor + 4 + length]
        order.append(tag)
        cursor += 4 + length
    assert cursor == len(data)
    assert order == sorted(order), 'RAF records must stay in TIFF tag order'
    return result


def preview_jpeg():
    """A stock-shaped X70 preview JPEG with the stock 49-entry MakerNote."""
    entries = [
        (0x0000, 7, 4, b'0130'),
        (0x0010, 2, 48, b'FC  B2822975     00000000000000000000000000CAFE\0'),
        (0x1000, 2, 8, b'NORMAL \0'),
        (0x100a, 9, 2, b'\0' * 8),
        (0x1011, 10, 1, b'\0' * 8),
        (0x1044, 4, 1, struct.pack('<I', 16)),
        (0x1050, 3, 1, struct.pack('<H', 0)),
        (0x1430, 7, 129, b'\0' * 129),
    ]
    entries.extend((0x2000 + index, 3, 1, struct.pack('<H', 0)) for index in range(41))
    entries.sort()
    assert len(entries) == 49
    note = bytearray(808)
    note[:8] = b'FUJIFILM'
    struct.pack_into('<I', note, 8, 12)
    struct.pack_into('<H', note, 12, len(entries))
    cursor, data = 14, 12 + 2 + len(entries) * 12 + 4
    for tag, kind, count, value in entries:
        width = {3: 2, 8: 2, 4: 4, 9: 4, 5: 8, 10: 8}.get(kind, 1)
        struct.pack_into('<HHI', note, cursor, tag, kind, count)
        size = width * count
        if size > 4:
            struct.pack_into('<I', note, cursor + 8, data)
            note[data:data + size] = value
            data += size
        else:
            note[cursor + 8:cursor + 12] = value.ljust(4, b'\0')[:4]
        cursor += 12
    struct.pack_into('<I', note, cursor, 0)
    assert data == 807

    tiff = bytearray(44 + len(note))
    tiff[:4] = b'II*\0'
    struct.pack_into('<I', tiff, 4, 8)
    struct.pack_into('<H', tiff, 8, 1)
    struct.pack_into('<HHI', tiff, 10, 0x8769, 4, 1)
    struct.pack_into('<I', tiff, 18, 26)
    struct.pack_into('<H', tiff, 26, 1)
    struct.pack_into('<HHI', tiff, 28, 0x927c, 7, len(note))
    struct.pack_into('<I', tiff, 36, 44)
    tiff[44:] = note
    app1 = b'Exif\0\0' + bytes(tiff)
    sof = bytes([8]) + struct.pack('>HH', 1280, 1920) + bytes([3, 1, 0x22, 0, 2, 0x11, 1, 3, 0x11, 1])
    return (b'\xff\xd8\xff\xe1' + struct.pack('>H', len(app1) + 2) + app1 +
            b'\xff\xc0' + struct.pack('>H', len(sof) + 2) + sof + b'\xff\xd9')


def preview_makernote(jpeg):
    length, = struct.unpack_from('>H', jpeg, 4)
    tiff = jpeg[12:4 + length]
    ifd0, = struct.unpack_from('<I', tiff, 4)
    count, = struct.unpack_from('<H', tiff, ifd0)
    exif = next(struct.unpack_from('<I', tiff, ifd0 + 2 + index * 12 + 8)[0]
                for index in range(count)
                if struct.unpack_from('<H', tiff, ifd0 + 2 + index * 12)[0] == 0x8769)
    count, = struct.unpack_from('<H', tiff, exif)
    row = next(exif + 2 + index * 12 for index in range(count)
               if struct.unpack_from('<H', tiff, exif + 2 + index * 12)[0] == 0x927c)
    size, offset = struct.unpack_from('<II', tiff, row + 4)
    return tiff[offset:offset + size]


def makernote_records(note):
    count, = struct.unpack_from('<H', note, 12)
    result, order = {}, []
    for index in range(count):
        row = 14 + index * 12
        tag, kind, size = struct.unpack_from('<HHI', note, row)
        value, = struct.unpack_from('<I', note, row + 8)
        width = {3: 2, 8: 2, 4: 4, 9: 4, 5: 8, 10: 8}.get(kind, 1) * size
        result[tag] = note[value:value + width] if width > 4 else note[row + 8:row + 12]
        order.append(tag)
    assert order == sorted(order)
    return result


class RawTeleconverterTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.builds = [modtest.runtime('raw-teleconverter')]
        cls.symbols = modtest.mod.build.read_symbols('app')
        cls.firmware = Firmware(DEFAULT_ELF)

    def fixtures(self):
        for build in self.builds:
            f = NativeFixture(build, extra_sections=('overlay4a', 'overlay4b'))
            f.symbols = dict(self.symbols)
            with (build / 'mods.elf').open('rb') as stream:
                f.symbols.update({s.name: s['st_value'] for s in
                    ELFFile(stream).get_section_by_name('.symtab').iter_symbols()})
            yield f

    def test_preview_makernote_records_the_teleconverter_crop(self):
        jpeg = preview_jpeg()
        for numerator, denominator, expected in (
                (3920, 4896, (192, 128, 1536, 1024)),
                (2744, 4896, (422, 282, 1076, 716))):
            for f in self.fixtures():
                buffer = f.h.alloc(len(jpeg), data=jpeg)
                with self.subTest(build=f.build.name, numerator=numerator):
                    width = (4896 * numerator // denominator) & ~1
                    height = (3264 * numerator // denominator) & ~1
                    left = ((4896 - width) // 2) & ~1
                    top = ((3264 - height) // 2) & ~1
                    crop = f.h.alloc(12, data=struct.pack('<6H', left, top, left + width,
                                                        top + height, 4896, 3264))
                    self.assertEqual(f.call(f.symbols['FM_capture_crop_write_jpeg'],
                                            (buffer, len(jpeg), crop, 1, 1)), 1)
                    note = preview_makernote(f.h.read(buffer, len(jpeg)))
                    fields = makernote_records(note)
                    self.assertEqual(struct.unpack_from('<I', fields[0x104d]), (8,))
                    self.assertEqual(fields[0x1051][0], 1)
                    left, top, width, height = expected
                    self.assertEqual(struct.unpack_from('<2I', fields[0x1052]), (left, top))
                    self.assertEqual(struct.unpack_from('<2I', fields[0x1053]), (width, height))
                    self.assertEqual(fields[0x10], b'FC  B2822975     00000000000000000000000000CAFE\0')
                    self.assertEqual(fields[0x1000], b'NORMAL \0')
                    self.assertLessEqual(len(fields[0x1430]), 129)

    def test_resolver_removes_only_raw_exclusion(self):
        stock = NativeFixture()
        # Compare the real stock resolver for each mode/drive/zoom combination.
        # RAW must resolve exactly as JPEG, preserving its remaining restrictions.
        for f in self.fixtures():
            original = stock.h.alloc(0x11c)
            selected = f.h.alloc(0x11c)
            for mode in range(0x30):
                for drive in (0, 1, 4):
                    for zoom in (0, 1):
                        source = bytearray(0x11c)
                        struct.pack_into('<2I', source, 0, drive, 1)
                        struct.pack_into('<I', source, 0x3c, mode)
                        struct.pack_into('<I', source, 0xd8, zoom)
                        stock.h.write(original, source)
                        expected = stock.call(self.symbols['ui_table_resolve_super_resolution_zoom_d8'],
                                              (original, 0, 0))
                        for raw_disabled in (0, 1):
                            struct.pack_into('<I', source, 4, raw_disabled)
                            f.h.write(selected, source)
                            with self.subTest(build=f.build.name, mode=mode, drive=drive,
                                              zoom=zoom, raw_disabled=raw_disabled):
                                actual = f.call(f.symbols['ui_table_resolve_super_resolution_zoom_d8'],
                                                (selected, 0, 0))
                                self.assertEqual(actual, expected)
                                self.assertEqual(f.h.read(selected, len(source)), source)

    def test_xe2_quality_resolver_is_not_a_teleconverter_policy_port(self):
        import json
        from decomp.tools import mod_layout
        target=json.loads((DIRECTORY.parent/'targets/xe2-411.json').read_text())
        _,fields=mod_layout.load(target)
        required,errors=mod_layout.requirements([modtest.mod.load_lib('stock-settings/exr2/raw-compatibility')],fields)
        self.assertIn('RAW_TELECONVERTER_COMPATIBILITY',required)
        self.assertEqual(errors,[
            'lib-stock-settings/exr2/raw-compatibility: RAW_TELECONVERTER_COMPATIBILITY: layout incomplete: '
            'raw_teleconverter_compatibility: no unique identical code/data witness'])

    def source_tags(self, native_aspect=1):
        # A complete synthetic stock metadata source, using the verified table
        # offsets/element widths rather than changing the serializer's callees.
        source = bytearray(22052)
        table = self.symbols['raf_record_rules']
        for index in range(10):
            tag, length, width, _, _, offset = struct.unpack('<HHHbbi', self.firmware.read(table + index * 12, 12))
            if tag in (0x100, 0x110, 0x111):
                value = {0x100: (3296, 4992), 0x110: (16, 24), 0x111: (3264, 4896)}[tag]
                source[offset:offset + length] = struct.pack('<2H', *value)
            elif tag == 0xc000:
                source[offset + 0xd4] = native_aspect
        return source

    def test_raf_zoom_hints_compose_with_aspect_and_preserve_sensor_data(self):
        source = self.source_tags()
        for f in self.fixtures():
            incoming = f.h.alloc(len(source), data=source)
            output = f.h.alloc(0x6000)
            settings = f.symbols['ui_input_settings']
            f.put(settings, 1)
            f.put(settings + 0x68, 1)
            for name in ('ui_save_aspect_input_code', 'ui_reconcile_record_setting_availability',
                         'ui_reset_and_save_electronic_zoom_position', 'playback_post_event_41e9'):
                f.h.stub(f.symbols[name], 0, label='Isolated aspect-setting service boundary')
            f.h.stub(f.symbols['ui_setting_value_passes_primary_flags'], 1,
                     label='Isolated supported still-mode aspect availability')
            for aspect, native in (((3, 2), 1), ((65, 24), 1),
                                   ((16, 9), 2), ((1, 1), 3)):
                source = self.source_tags(native)
                f.h.write(incoming, source)
                f.put(settings + 0x68, native)
                # Commit through the feature API; popup apply only stages a preview.
                f.call(f.symbols['FM_AspectChoice_select'], (aspect[0] | aspect[1] << 16,))
                self.assertEqual(f.call(f.symbols['FM_AspectChoice_current'], ()),
                                 aspect[0] | aspect[1] << 16)
                for zoom in range(3):
                    for raw in (1, 2):
                        f.put(settings + 0x6c, raw)
                        f.put(settings + 0x67c, int(zoom != 0))
                        f.put(settings + 0x688, zoom)
                        size = f.call(f.symbols['metadata_write_raf_tags'], (output, incoming))
                        actual = records(f.h.read(output, size))
                        with self.subTest(build=f.build.name, aspect=aspect, zoom=zoom, raw=raw):
                            self.assertEqual(actual[0x100], struct.pack('>2H', 3296, 4992))
                            self.assertEqual(actual[0x110], struct.pack('>2H', 16, 24))
                            self.assertEqual(actual[0x111], struct.pack('>2H', 3264, 4896))
                            if aspect not in ((3, 2), (16, 9), (1, 1)) or zoom:
                                self.assertEqual(actual[0x115], struct.pack('>2H', *aspect[::-1]))
                            else:
                                self.assertNotIn(0x115, actual)
                                self.assertEqual(struct.unpack_from('>I', f.h.read(output, 4))[0], 10)
                                self.assertEqual(actual[0xc000][0xd4], native)
                            if zoom:
                                self.assertEqual(actual[0x117], struct.pack('>I', 1))
                                h, w = struct.unpack('>2H', actual[0x119])
                                top, left = struct.unpack('>2H', actual[0x118])
                                self.assertEqual((w, h), ((3920, 2612), (2744, 1828))[zoom - 1])
                                self.assertEqual((2 * left + w, 2 * top + h), (4896, 3264))
                            else:
                                self.assertTrue({0x117, 0x118, 0x119}.isdisjoint(actual))
                            self.assertEqual(f.h.read(incoming, len(source)), source)


if __name__ == '__main__':
    unittest.main()
